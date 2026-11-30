// This is free and unencumbered software released into the public domain.
// For more information, please refer to <http://unlicense.org>

#include "tiny-gizmo.hpp"

#include <assert.h>
#include <memory>       
#include <vector>
#include <iostream>
#include <functional>
#include <algorithm>
#include <map>
#include <string>
#include <chrono>

using namespace minalg;
using namespace tinygizmo;

///////////////////////
//   Utility Math    //
///////////////////////

static const float4x4 Identity4x4 = { { 1, 0, 0, 0 },{ 0, 1, 0, 0 },{ 0, 0, 1, 0 },{ 0, 0, 0, 1 } };
static const float3x3 Identity3x3 = { { 1, 0, 0 },{ 0, 1, 0 },{ 0, 0, 1 } };
static const float tau = 6.28318530718f;

void flush_to_zero(float3 & f)
{
    if (std::abs(f.x) < 0.02f) f.x = 0.f;
    if (std::abs(f.y) < 0.02f) f.y = 0.f;
    if (std::abs(f.z) < 0.02f) f.z = 0.f;
}

// 32 bit Fowler–Noll–Vo Hash
uint32_t hash_fnv1a(const std::string & str)
{
    static const uint32_t fnv1aBase32 = 0x811C9DC5u;
    static const uint32_t fnv1aPrime32 = 0x01000193u;

    uint32_t result = fnv1aBase32;

    for (auto & c : str)
    {
        result ^= static_cast<uint32_t>(c);
        result *= fnv1aPrime32;
    }
    return result;
}

float3 snap(const float3 & value, const float snap)
{
    if (snap > 0.0f) return float3(floor(value / snap) * snap);
    return value;
}

float4 make_rotation_quat_axis_angle(const float3 & axis, float angle)
{
    return{ axis * std::sin(angle / 2), std::cos(angle / 2) };
}

float4 make_rotation_quat_between_vectors_snapped(const float3 & from, const float3 & to, const float angle)
{
    auto a = normalize(from);
    auto b = normalize(to);
    auto snappedAcos = std::floor(std::acos(dot(a, b)) / angle) * angle;
    return make_rotation_quat_axis_angle(normalize(cross(a, b)), snappedAcos);
}

template<typename T> T clamp(const T & val, const T & min, const T & max) { return std::min(std::max(val, min), max); }

struct gizmo_mesh_component { geometry_mesh mesh; float4 base_color, highlight_color; };
struct gizmo_renderable { geometry_mesh mesh; float4 color; };

struct ray { float3 origin, direction; };
ray transform(const rigid_transform & p, const ray & r) { return{ p.transform_point(r.origin), p.transform_vector(r.direction) }; }
ray detransform(const rigid_transform & p, const ray & r) { return{ p.detransform_point(r.origin), p.detransform_vector(r.direction) }; }
float3 transform_coord(const float4x4 & transform, const float3 & coord) { auto r = mul(transform, float4(coord, 1)); return (r.xyz() / r.w); }
float3 transform_vector(const float4x4 & transform, const float3 & vector) { return mul(transform, float4(vector, 0)).xyz(); }
void transform(const float scale, ray & r) { r.origin *= scale; r.direction *= scale; }
void detransform(const float scale, ray & r) { r.origin /= scale; r.direction /= scale; }

/////////////////////////////////////////
// Ray-Geometry Intersection Functions //
/////////////////////////////////////////

bool intersect_ray_plane(const ray & ray, const float4 & plane, float * hit_t)
{
    float denom = dot(plane.xyz(), ray.direction);
    if (std::abs(denom) == 0) return false;
    if (hit_t) *hit_t = -dot(plane, float4(ray.origin, 1)) / denom;
    return true;
}

bool intersect_ray_triangle(const ray & ray, const float3 & v0, const float3 & v1, const float3 & v2, float * hit_t)
{
    auto e1 = v1 - v0, e2 = v2 - v0, h = cross(ray.direction, e2);
    auto a = dot(e1, h);
    if (std::abs(a) == 0) return false;

    float f = 1 / a;
    auto s = ray.origin - v0;
    auto u = f * dot(s, h);
    if (u < 0 || u > 1) return false;

    auto q = cross(s, e1);
    auto v = f * dot(ray.direction, q);
    if (v < 0 || u + v > 1) return false;

    auto t = f * dot(e2, q);
    if (t < 0) return false;

    if (hit_t) *hit_t = t;
    return true;
}

bool intersect_ray_mesh(const ray & ray, const geometry_mesh & mesh, float * hit_t)
{
    float best_t = std::numeric_limits<float>::infinity(), t;
    int32_t best_tri = -1;
    for (auto & tri : mesh.triangles)
    {
        if (intersect_ray_triangle(ray, mesh.vertices[tri[0]].position, mesh.vertices[tri[1]].position, mesh.vertices[tri[2]].position, &t) && t < best_t)
        {
            best_t = t;
            best_tri = uint32_t(&tri - mesh.triangles.data());
        }
    }
    if (best_tri == -1) return false;
    if (hit_t) *hit_t = best_t;
    return true;
}

///////////////////////////////
// Geometry + Mesh Utilities //
///////////////////////////////

void compute_normals(geometry_mesh & mesh)
{
    static const double NORMAL_EPSILON = 0.0001;

    std::vector<uint32_t> uniqueVertIndices(mesh.vertices.size(), 0);
    for (uint32_t i = 0; i < uniqueVertIndices.size(); ++i)
    {
        if (uniqueVertIndices[i] == 0)
        {
            uniqueVertIndices[i] = i + 1;
            const float3 v0 = mesh.vertices[i].position;
            for (auto j = i + 1; j < mesh.vertices.size(); ++j)
            {
                const float3 v1 = mesh.vertices[j].position;
                if (length2(v1 - v0) < NORMAL_EPSILON)
                {
                    uniqueVertIndices[j] = uniqueVertIndices[i];
                }
            }
        }
    }

    uint32_t idx0, idx1, idx2;
    for (auto & t : mesh.triangles)
    {
        idx0 = uniqueVertIndices[t.x] - 1;
        idx1 = uniqueVertIndices[t.y] - 1;
        idx2 = uniqueVertIndices[t.z] - 1;

        geometry_vertex & v0 = mesh.vertices[idx0], &v1 = mesh.vertices[idx1], &v2 = mesh.vertices[idx2];
        const float3 n = cross(v1.position - v0.position, v2.position - v0.position);
        v0.normal += n; v1.normal += n; v2.normal += n;
    }

    for (uint32_t i = 0; i < mesh.vertices.size(); ++i) mesh.vertices[i].normal = mesh.vertices[uniqueVertIndices[i] - 1].normal;
    for (geometry_vertex & v : mesh.vertices) v.normal = normalize(v.normal);
}

geometry_mesh make_box_geometry(const float3 & min_bounds, const float3 & max_bounds)
{
    const auto a = min_bounds, b = max_bounds;
    geometry_mesh mesh;
    mesh.vertices = {
        { { a.x, a.y, a.z },{ -1,0,0 } }, { { a.x, a.y, b.z },{ -1,0,0 } },
        { { a.x, b.y, b.z },{ -1,0,0 } }, { { a.x, b.y, a.z },{ -1,0,0 } },
        { { b.x, a.y, a.z },{ +1,0,0 } }, { { b.x, b.y, a.z },{ +1,0,0 } },
        { { b.x, b.y, b.z },{ +1,0,0 } }, { { b.x, a.y, b.z },{ +1,0,0 } },
        { { a.x, a.y, a.z },{ 0,-1,0 } }, { { b.x, a.y, a.z },{ 0,-1,0 } },
        { { b.x, a.y, b.z },{ 0,-1,0 } }, { { a.x, a.y, b.z },{ 0,-1,0 } },
        { { a.x, b.y, a.z },{ 0,+1,0 } }, { { a.x, b.y, b.z },{ 0,+1,0 } },
        { { b.x, b.y, b.z },{ 0,+1,0 } }, { { b.x, b.y, a.z },{ 0,+1,0 } },
        { { a.x, a.y, a.z },{ 0,0,-1 } }, { { a.x, b.y, a.z },{ 0,0,-1 } },
        { { b.x, b.y, a.z },{ 0,0,-1 } }, { { b.x, a.y, a.z },{ 0,0,-1 } },
        { { a.x, a.y, b.z },{ 0,0,+1 } }, { { b.x, a.y, b.z },{ 0,0,+1 } },
        { { b.x, b.y, b.z },{ 0,0,+1 } }, { { a.x, b.y, b.z },{ 0,0,+1 } },
    };
    mesh.triangles = { { 0,1,2 },{ 0,2,3 },{ 4,5,6 },{ 4,6,7 },{ 8,9,10 },
                       { 8,10,11 },{ 12,13,14 },{ 12,14,15 },{ 16,17,18 },
                       { 16,18,19 },{ 20,21,22 },{ 20,22,23 } };
    return mesh;
}

geometry_mesh make_cylinder_geometry(const float3 & axis, const float3 & arm1, const float3 & arm2, uint32_t slices)
{
    // Generated curved surface
    geometry_mesh mesh;

    for (uint32_t i = 0; i <= slices; ++i)
    {
        const float tex_s = static_cast<float>(i) / slices, angle = (float)(i%slices) * tau / slices;
        const float3 arm = arm1 * std::cos(angle) + arm2 * std::sin(angle);
        mesh.vertices.push_back({ arm, normalize(arm) });
        mesh.vertices.push_back({ arm + axis, normalize(arm) });
    }
    for (uint32_t i = 0; i < slices; ++i)
    {
        mesh.triangles.push_back({ i * 2, i * 2 + 2, i * 2 + 3 });
        mesh.triangles.push_back({ i * 2, i * 2 + 3, i * 2 + 1 });
    }

    // Generate caps
    uint32_t base = (uint32_t) mesh.vertices.size();
    for (uint32_t i = 0; i < slices; ++i)
    {
        const float angle = static_cast<float>(i%slices) * tau / slices, c = std::cos(angle), s = std::sin(angle);
        const float3 arm = arm1 * c + arm2 * s;
        mesh.vertices.push_back({ arm + axis, normalize(axis) });
        mesh.vertices.push_back({ arm, -normalize(axis) });
    }
    for (uint32_t i = 2; i < slices; ++i)
    {
        mesh.triangles.push_back({ base, base + i * 2 - 2, base + i * 2 });
        mesh.triangles.push_back({ base + 1, base + i * 2 + 1, base + i * 2 - 1 });
    }
    return mesh;
}

geometry_mesh make_lathed_geometry(const float3 & axis, const float3 & arm1, const float3 & arm2, int slices, const std::vector<float2> & points, const float eps = 0.0f)
{
    geometry_mesh mesh;
    for (int i = 0; i <= slices; ++i)
    {
        const float angle = (static_cast<float>(i % slices) * tau / slices) + (tau/8.f), c = std::cos(angle), s = std::sin(angle);
        const float3x2 mat = { axis, arm1 * c + arm2 * s };
        for (auto & p : points) mesh.vertices.push_back({ mul(mat, p) + eps, float3(0.f) });

        if (i > 0)
        {
            for (uint32_t j = 1; j < (uint32_t) points.size(); ++j)
            {
                uint32_t i0 = (i - 1)* uint32_t(points.size()) + (j - 1);
                uint32_t i1 = (i - 0)* uint32_t(points.size()) + (j - 1);
                uint32_t i2 = (i - 0)* uint32_t(points.size()) + (j - 0);
                uint32_t i3 = (i - 1)* uint32_t(points.size()) + (j - 0);
                mesh.triangles.push_back({ i0,i1,i2 });
                mesh.triangles.push_back({ i0,i2,i3 });
            }
        }
    }
    compute_normals(mesh);
    return mesh;
}

//////////////////////////////////
// Gizmo Context Implementation //
//////////////////////////////////

enum class interact
{
    none,
    translate_x, translate_y, translate_z,
    translate_yz, translate_zx, translate_xy,
    translate_xyz,
    rotate_x, rotate_y, rotate_z,
    scale_x, scale_y, scale_z,
    scale_xyz,
};

struct interaction_state
{
    bool active{ false };                   // Flag to indicate if the gizmo is being actively manipulated
    bool hover{ false };                    // Flag to indicate if the gizmo is being hovered
    float3 original_position;               // Original position of an object being manipulated with a gizmo
    float4 original_orientation;            // Original orientation of an object being manipulated with a gizmo
    float3 original_scale;                  // Original scale of an object being manipulated with a gizmo
    float3 click_offset;                    // Offset from position of grabbed object to coordinates of clicked point
    interact interaction_mode;              // Currently active component
};

// Frozen state of one shared-pivot selection rotation gesture (see rotate_selection_gizmo)
struct selection_gizmo_state
{
    bool active{ false };                   // A drag is currently captured on one of the rings
    bool blocked{ false };                  // Cancelled while held; recapture blocked until a release frame
    int axis{ 0 };                          // Frozen ring axis: 0=x, 1=y, 2=z
    float3 axis_world{ 1, 0, 0 };           // Frozen unit world-space rotation axis
    float3 pivot{ 0, 0, 0 };                // Frozen world-space pivot
    float4 frame{ 0, 0, 0, 1 };             // Frozen normalized ring orientation
    float draw_scale{ 1.f };                // Frozen draw scale (screenspace or world)
    float snap{ 0.f };                      // Frozen snap step in radians (0 disables snapping)
    double accumulated{ 0.0 };              // Unsnapped signed angle accumulated since the press
    float3 last_arm{ 1, 0, 0 };             // Last valid in-plane arm (unit length)
    std::vector<uint32_t> edited_ids;       // Selected nodes without a selected ancestor, sorted by id
    std::vector<float4x4> original_locals;  // Frozen locals of the edited nodes (for cancel)
    std::vector<double4x4> original_worlds; // Frozen worlds of the edited nodes
    std::vector<double4x4> inv_parent_worlds; // Frozen inverses of the edited nodes' actual parent worlds
};

struct gizmo_context::gizmo_context_impl
{
    gizmo_context * ctx;

    gizmo_context_impl(gizmo_context * ctx);

    std::map<interact, gizmo_mesh_component> mesh_components;
    std::vector<gizmo_renderable> drawlist;

    transform_mode mode{ transform_mode::translate };

    std::map<uint32_t, interaction_state> gizmos;
    std::map<uint32_t, selection_gizmo_state> selection_gizmos;

    gizmo_application_state active_state;
    gizmo_application_state last_state;
    bool local_toggle{ true };              // State to describe if the gizmo should use transform-local math
    bool has_clicked{ false };              // State to describe if the user has pressed the left mouse button during the last frame
    bool has_released{ false };             // State to describe if the user has released the left mouse button during the last frame

    // Public methods
    void update(const gizmo_application_state & state);
    void draw();
};

gizmo_context::gizmo_context_impl::gizmo_context_impl(gizmo_context * ctx) : ctx(ctx)
{
    std::vector<float2> arrow_points            = { { 0.25f, 0 }, { 0.25f, 0.05f },{ 1, 0.05f },{ 1, 0.10f },{ 1.2f, 0 } };
    std::vector<float2> mace_points             = { { 0.25f, 0 }, { 0.25f, 0.05f },{ 1, 0.05f },{ 1, 0.1f },{ 1.25f, 0.1f }, { 1.25f, 0 } };
    std::vector<float2> ring_points             = { { +0.025f, 1 },{ -0.025f, 1 },{ -0.025f, 1 },{ -0.025f, 1.1f },{ -0.025f, 1.1f },{ +0.025f, 1.1f },{ +0.025f, 1.1f },{ +0.025f, 1 } };
    mesh_components[interact::translate_x]      = { make_lathed_geometry({ 1,0,0 },{ 0,1,0 },{ 0,0,1 }, 16, arrow_points), { 1,0.5f,0.5f, 1.f }, { 1,0,0, 1.f } };
    mesh_components[interact::translate_y]      = { make_lathed_geometry({ 0,1,0 },{ 0,0,1 },{ 1,0,0 }, 16, arrow_points), { 0.5f,1,0.5f, 1.f }, { 0,1,0, 1.f } };
    mesh_components[interact::translate_z]      = { make_lathed_geometry({ 0,0,1 },{ 1,0,0 },{ 0,1,0 }, 16, arrow_points), { 0.5f,0.5f,1, 1.f }, { 0,0,1, 1.f } };
    mesh_components[interact::translate_yz]     = { make_box_geometry({ -0.01f,0.25,0.25 },{ 0.01f,0.75f,0.75f }), { 0.5f,1,1, 0.5f }, { 0,1,1, 0.6f } };
    mesh_components[interact::translate_zx]     = { make_box_geometry({ 0.25,-0.01f,0.25 },{ 0.75f,0.01f,0.75f }), { 1,0.5f,1, 0.5f }, { 1,0,1, 0.6f } };
    mesh_components[interact::translate_xy]     = { make_box_geometry({ 0.25,0.25,-0.01f },{ 0.75f,0.75f,0.01f }), { 1,1,0.5f, 0.5f }, { 1,1,0, 0.6f } };
    mesh_components[interact::translate_xyz]    = { make_box_geometry({ -0.05f,-0.05f,-0.05f },{ 0.05f,0.05f,0.05f }),{ 0.9f, 0.9f, 0.9f, 0.25f },{ 1,1,1, 0.35f } };
    mesh_components[interact::rotate_x]         = { make_lathed_geometry({ 1,0,0 },{ 0,1,0 },{ 0,0,1 }, 32, ring_points, 0.003f), { 1, 0.5f, 0.5f, 1.f }, { 1, 0, 0, 1.f } };
    mesh_components[interact::rotate_y]         = { make_lathed_geometry({ 0,1,0 },{ 0,0,1 },{ 1,0,0 }, 32, ring_points, -0.003f), { 0.5f,1,0.5f, 1.f }, { 0,1,0, 1.f } };
    mesh_components[interact::rotate_z]         = { make_lathed_geometry({ 0,0,1 },{ 1,0,0 },{ 0,1,0 }, 32, ring_points), { 0.5f,0.5f,1, 1.f }, { 0,0,1, 1.f } };
    mesh_components[interact::scale_x]          = { make_lathed_geometry({ 1,0,0 },{ 0,1,0 },{ 0,0,1 }, 16, mace_points),{ 1,0.5f,0.5f, 1.f },{ 1,0,0, 1.f } };
    mesh_components[interact::scale_y]          = { make_lathed_geometry({ 0,1,0 },{ 0,0,1 },{ 1,0,0 }, 16, mace_points),{ 0.5f,1,0.5f, 1.f },{ 0,1,0, 1.f } };
    mesh_components[interact::scale_z]          = { make_lathed_geometry({ 0,0,1 },{ 1,0,0 },{ 0,1,0 }, 16, mace_points),{ 0.5f,0.5f,1, 1.f },{ 0,0,1, 1.f } };
}

void gizmo_context::gizmo_context_impl::update(const gizmo_application_state & state)
{
    active_state = state;
    local_toggle = (!last_state.hotkey_local && active_state.hotkey_local && active_state.hotkey_ctrl) ? !local_toggle : local_toggle;
    has_clicked = (!last_state.mouse_left && active_state.mouse_left) ? true : false;
    has_released = (last_state.mouse_left && !active_state.mouse_left) ? true : false;
    drawlist.clear();
}

void gizmo_context::gizmo_context_impl::draw()
{
    if (ctx->render)
    {
        geometry_mesh r; // Combine all gizmo sub-meshes into one super-mesh
        for (auto & m : drawlist)
        {
            uint32_t numVerts = (uint32_t) r.vertices.size();
            auto it = r.vertices.insert(r.vertices.end(), m.mesh.vertices.begin(), m.mesh.vertices.end());
            for (auto & f : m.mesh.triangles) r.triangles.push_back({numVerts + f.x, numVerts + f.y, numVerts + f.z });
            for (; it != r.vertices.end(); ++it) it->color = m.color; // Take the color and shove it into a per-vertex attribute
        }
        ctx->render(r);
    }
    last_state = active_state;
}

// This will calculate a scale constant based on the number of screenspace pixels passed as pixel_scale.
float scale_screenspace(gizmo_context::gizmo_context_impl & g, const float3 position, const float pixel_scale)
{
    float dist = length(position - g.active_state.cam.position);
    return std::tan(g.active_state.cam.yfov) * dist * (pixel_scale / g.active_state.viewport_size.y);
}

// The only purpose of this is readability: to reduce the total column width of the intersect(...) statements in every gizmo
bool intersect(gizmo_context::gizmo_context_impl & g, const ray & r, interact i, float & t, const float best_t)
{
    if (intersect_ray_mesh(r, g.mesh_components[i].mesh, &t) && t < best_t) return true;
    return false;
}

///////////////////////////////////
// Private Gizmo Implementations //
///////////////////////////////////

void axis_rotation_dragger(const uint32_t id, gizmo_context::gizmo_context_impl & g, const float3 & axis, const float3 & center, const float4 & start_orientation, float4 & orientation)
{
    interaction_state & interaction = g.gizmos[id];

    if (g.active_state.mouse_left)
    {
        rigid_transform original_pose = { start_orientation, interaction.original_position };
        float3 the_axis = original_pose.transform_vector(axis);
        float4 the_plane = { the_axis, -dot(the_axis, interaction.click_offset) };
        const ray r = { g.active_state.ray_origin, g.active_state.ray_direction };

        float t;
        if (intersect_ray_plane(r, the_plane, &t))
        {
            float3 center_of_rotation = interaction.original_position + the_axis * dot(the_axis, interaction.click_offset - interaction.original_position);
            float3 arm1 = normalize(interaction.click_offset - center_of_rotation);
            float3 arm2 = normalize(r.origin + r.direction * t - center_of_rotation);

            float d = dot(arm1, arm2);
            if (d > 0.999f) { orientation = start_orientation; return; }

            float angle = std::acos(d);
            if (angle < 0.001f) { orientation = start_orientation; return; }

            if (g.active_state.snap_rotation)
            {
                auto snapped = make_rotation_quat_between_vectors_snapped(arm1, arm2, g.active_state.snap_rotation);
                orientation = qmul(snapped, start_orientation);
            }
            else
            {
                auto a = normalize(cross(arm1, arm2));
                orientation = qmul(rotation_quat(a, angle), start_orientation);
            }
        }
    }
}

void plane_translation_dragger(const uint32_t id, gizmo_context::gizmo_context_impl & g, const float3 & plane_normal, float3 & point)
{
    interaction_state & interaction = g.gizmos[id];

    // Mouse clicked
    if (g.has_clicked) interaction.original_position = point;

    if (g.active_state.mouse_left)
    {
        // Define the plane to contain the original position of the object
        const float3 plane_point = interaction.original_position;
        const ray r = { g.active_state.ray_origin, g.active_state.ray_direction };

        // If an intersection exists between the ray and the plane, place the object at that point
        const float denom = dot(r.direction, plane_normal);
        if (std::abs(denom) == 0) return;

        const float t = dot(plane_point - r.origin, plane_normal) / denom;
        if (t < 0) return;

        point = r.origin + r.direction * t;

        if (g.active_state.snap_translation) point = snap(point, g.active_state.snap_translation);
    }
}

void axis_translation_dragger(const uint32_t id, gizmo_context::gizmo_context_impl & g, const float3 & axis, float3 & point)
{
    interaction_state & interaction = g.gizmos[id];

    if (g.active_state.mouse_left)
    {
        // First apply a plane translation dragger with a plane that contains the desired axis and is oriented to face the camera
        const float3 plane_tangent = cross(axis, point - g.active_state.cam.position);
        const float3 plane_normal = cross(axis, plane_tangent);
        plane_translation_dragger(id, g, plane_normal, point);

        // Constrain object motion to be along the desired axis
        point = interaction.original_position + axis * dot(point - interaction.original_position, axis);
    }
}

///////////////////////////////
//   Gizmo Implementations   //
///////////////////////////////

void position_gizmo(const std::string & name, gizmo_context::gizmo_context_impl & g, const float4 & orientation, float3 & position)
{
    rigid_transform p = rigid_transform(g.local_toggle ? orientation : float4(0, 0, 0, 1), position);
    const float draw_scale = (g.active_state.screenspace_scale > 0.f) ? scale_screenspace(g, p.position, g.active_state.screenspace_scale) : 1.f;
    const uint32_t id = hash_fnv1a(name);

    // interaction_mode will only change on clicked
    if (g.has_clicked) g.gizmos[id].interaction_mode = interact::none;

    {
        interact updated_state = interact::none;
        auto ray = detransform(p, { g.active_state.ray_origin, g.active_state.ray_direction });
        detransform(draw_scale, ray);

        float best_t = std::numeric_limits<float>::infinity(), t;
        if (intersect(g, ray, interact::translate_x, t, best_t)) { updated_state = interact::translate_x;     best_t = t; }
        if (intersect(g, ray, interact::translate_y, t, best_t)) { updated_state = interact::translate_y;     best_t = t; }
        if (intersect(g, ray, interact::translate_z, t, best_t)) { updated_state = interact::translate_z;     best_t = t; }
        if (intersect(g, ray, interact::translate_yz, t, best_t)) { updated_state = interact::translate_yz;   best_t = t; }
        if (intersect(g, ray, interact::translate_zx, t, best_t)) { updated_state = interact::translate_zx;   best_t = t; }
        if (intersect(g, ray, interact::translate_xy, t, best_t)) { updated_state = interact::translate_xy;   best_t = t; }
        if (intersect(g, ray, interact::translate_xyz, t, best_t)) { updated_state = interact::translate_xyz; best_t = t; }

        if (g.has_clicked)
        {
            g.gizmos[id].interaction_mode = updated_state;

            if (g.gizmos[id].interaction_mode != interact::none)
            {
                transform(draw_scale, ray);
                g.gizmos[id].click_offset = g.local_toggle ? p.transform_vector(ray.origin + ray.direction*t) : ray.origin + ray.direction*t;
                g.gizmos[id].active = true;
            }
            else g.gizmos[id].active = false;
        }

        g.gizmos[id].hover = (best_t == std::numeric_limits<float>::infinity()) ? false : true;
    }
 
    std::vector<float3> axes;
    if (g.local_toggle) axes = { qxdir(p.orientation), qydir(p.orientation), qzdir(p.orientation) };
    else axes = { { 1, 0, 0 },{ 0, 1, 0 },{ 0, 0, 1 } };

    if (g.gizmos[id].active)
    {
        position += g.gizmos[id].click_offset;
        switch (g.gizmos[id].interaction_mode)
        {
        case interact::translate_x: axis_translation_dragger(id, g, axes[0], position); break;
        case interact::translate_y: axis_translation_dragger(id, g, axes[1], position); break;
        case interact::translate_z: axis_translation_dragger(id, g, axes[2], position); break;
        case interact::translate_yz: plane_translation_dragger(id, g, axes[0], position); break;
        case interact::translate_zx: plane_translation_dragger(id, g, axes[1], position); break;
        case interact::translate_xy: plane_translation_dragger(id, g, axes[2], position); break;
        case interact::translate_xyz: plane_translation_dragger(id, g, -minalg::qzdir(g.active_state.cam.orientation), position); break;
        }
        position -= g.gizmos[id].click_offset;
    }

    if (g.has_released)
    {
        g.gizmos[id].interaction_mode = interact::none;
        g.gizmos[id].active = false;
    }

    std::vector<interact> draw_interactions
    {
        interact::translate_x, interact::translate_y, interact::translate_z,
        interact::translate_yz, interact::translate_zx, interact::translate_xy,
        interact::translate_xyz
    };

    float4x4 modelMatrix = p.matrix();
    float4x4 scaleMatrix = scaling_matrix(float3(draw_scale));
    modelMatrix = mul(modelMatrix, scaleMatrix);

    for (auto c : draw_interactions)
    {
        gizmo_renderable r;
        r.mesh = g.mesh_components[c].mesh;
        r.color = (c == g.gizmos[id].interaction_mode) ? g.mesh_components[c].base_color : g.mesh_components[c].highlight_color;
        for (auto & v : r.mesh.vertices)
        {
            v.position = transform_coord(modelMatrix, v.position); // transform local coordinates into worldspace
            v.normal = transform_vector(modelMatrix, v.normal);
        }
        g.drawlist.push_back(r);
    }
}

void orientation_gizmo(const std::string & name, gizmo_context::gizmo_context_impl & g, const float3 & center, float4 & orientation)
{
    assert(length2(orientation) > float(1e-6));

    rigid_transform p = rigid_transform(g.local_toggle ? orientation : float4(0, 0, 0, 1), center); // Orientation is local by default
    const float draw_scale = (g.active_state.screenspace_scale > 0.f) ? scale_screenspace(g, p.position, g.active_state.screenspace_scale) : 1.f;
    const uint32_t id = hash_fnv1a(name);

    // interaction_mode will only change on clicked
    if (g.has_clicked) g.gizmos[id].interaction_mode = interact::none;

    {
        interact updated_state = interact::none;

        auto ray = detransform(p, { g.active_state.ray_origin, g.active_state.ray_direction });
        detransform(draw_scale, ray);
        float best_t = std::numeric_limits<float>::infinity(), t;

        if (intersect(g, ray, interact::rotate_x, t, best_t)) { updated_state = interact::rotate_x; best_t = t; }
        if (intersect(g, ray, interact::rotate_y, t, best_t)) { updated_state = interact::rotate_y; best_t = t; }
        if (intersect(g, ray, interact::rotate_z, t, best_t)) { updated_state = interact::rotate_z; best_t = t; }

        if (g.has_clicked)
        {
            g.gizmos[id].interaction_mode = updated_state;
            if (g.gizmos[id].interaction_mode != interact::none)
            {
                transform(draw_scale, ray);
                g.gizmos[id].original_position = center;
                g.gizmos[id].original_orientation = orientation;
                g.gizmos[id].click_offset = p.transform_point(ray.origin + ray.direction * t);
                g.gizmos[id].active = true;
            }
            else g.gizmos[id].active = false;
        }
    }

    float3 activeAxis;
    if (g.gizmos[id].active)
    {
        const float4 starting_orientation = g.local_toggle ? g.gizmos[id].original_orientation : float4(0, 0, 0, 1);
        switch (g.gizmos[id].interaction_mode)
        {
        case interact::rotate_x: axis_rotation_dragger(id, g, { 1, 0, 0 }, center, starting_orientation, p.orientation); activeAxis = { 1, 0, 0 }; break;
        case interact::rotate_y: axis_rotation_dragger(id, g, { 0, 1, 0 }, center, starting_orientation, p.orientation); activeAxis = { 0, 1, 0 }; break;
        case interact::rotate_z: axis_rotation_dragger(id, g, { 0, 0, 1 }, center, starting_orientation, p.orientation); activeAxis = { 0, 0, 1 }; break;
        }
    }

    if (g.has_released)
    {
        g.gizmos[id].interaction_mode = interact::none;
        g.gizmos[id].active = false;
    }

    float4x4 modelMatrix = p.matrix();
    float4x4 scaleMatrix = scaling_matrix(float3(draw_scale));
    modelMatrix = mul(modelMatrix, scaleMatrix);

    std::vector<interact> draw_interactions;
    if (!g.local_toggle && g.gizmos[id].interaction_mode != interact::none) draw_interactions = { g.gizmos[id].interaction_mode };
    else draw_interactions = { interact::rotate_x, interact::rotate_y, interact::rotate_z };

    for (auto c : draw_interactions)
    {
        gizmo_renderable r;
        r.mesh = g.mesh_components[c].mesh;
        r.color = (c == g.gizmos[id].interaction_mode) ? g.mesh_components[c].base_color : g.mesh_components[c].highlight_color;
        for (auto & v : r.mesh.vertices)
        {
            v.position = transform_coord(modelMatrix, v.position); // transform local coordinates into worldspace
            v.normal = transform_vector(modelMatrix, v.normal);
        }
        g.drawlist.push_back(r);
    }

    // For non-local transformations, we only present one rotation ring 
    // and draw an arrow from the center of the gizmo to indicate the degree of rotation
    if (g.local_toggle == false && g.gizmos[id].interaction_mode != interact::none)
    {
        interaction_state & interaction = g.gizmos[id];

        // Create orthonormal basis for drawing the arrow
        float3 a = qrot(p.orientation, interaction.click_offset - interaction.original_position);
        float3 zDir = normalize(activeAxis), xDir = normalize(cross(a, zDir)), yDir = cross(zDir, xDir);

        // Ad-hoc geometry
        std::initializer_list<float2> arrow_points = { { 0.0f, 0.f },{ 0.0f, 0.05f },{ 0.8f, 0.05f },{ 0.9f, 0.10f },{ 1.0f, 0 } };
        auto geo = make_lathed_geometry(yDir, xDir, zDir, 32, arrow_points);

        gizmo_renderable r;
        r.mesh = geo;
        r.color = float4(1);
        for (auto & v : r.mesh.vertices)
        {
            v.position = transform_coord(modelMatrix, v.position);
            v.normal = transform_vector(modelMatrix, v.normal);
        }
        g.drawlist.push_back(r);

        orientation = qmul(p.orientation, interaction.original_orientation);
    }
    else if (g.local_toggle == true && g.gizmos[id].interaction_mode != interact::none) orientation = p.orientation;
}

void axis_scale_dragger(const uint32_t & id, gizmo_context::gizmo_context_impl & g, const float3 & axis, const float3 & center, float3 & scale, const bool uniform)
{
    interaction_state & interaction = g.gizmos[id];

    if (g.active_state.mouse_left)
    {
        const float3 plane_tangent = cross(axis, center - g.active_state.cam.position);
        const float3 plane_normal = cross(axis, plane_tangent);

        float3 distance;
        if (g.active_state.mouse_left)
        {
            // Define the plane to contain the original position of the object
            const float3 plane_point = center;
            const ray ray = { g.active_state.ray_origin, g.active_state.ray_direction };

            // If an intersection exists between the ray and the plane, place the object at that point
            const float denom = dot(ray.direction, plane_normal);
            if (std::abs(denom) == 0) return;

            const float t = dot(plane_point - ray.origin, plane_normal) / denom;
            if (t < 0) return;

            distance = ray.origin + ray.direction * t;
        }

        float3 offset_on_axis = (distance - interaction.click_offset) * axis;
        flush_to_zero(offset_on_axis);
        float3 new_scale = interaction.original_scale + offset_on_axis;

        if (uniform) scale = float3(clamp(dot(distance, new_scale), 0.01f, 1000.f));
        else scale = float3(clamp(new_scale.x, 0.01f, 1000.f), clamp(new_scale.y, 0.01f, 1000.f), clamp(new_scale.z, 0.01f, 1000.f));
        if (g.active_state.snap_scale) scale = snap(scale, g.active_state.snap_scale);
    }
}

void scale_gizmo(const std::string & name, gizmo_context::gizmo_context_impl & g, const float4 & orientation, const float3 & center, float3 & scale)
{
    rigid_transform p = rigid_transform(orientation, center);
    const float draw_scale = (g.active_state.screenspace_scale > 0.f) ? scale_screenspace(g, p.position, g.active_state.screenspace_scale) : 1.f;
    const uint32_t id = hash_fnv1a(name);

    if (g.has_clicked) g.gizmos[id].interaction_mode = interact::none;

    {
        interact updated_state = interact::none;
        auto ray = detransform(p, { g.active_state.ray_origin, g.active_state.ray_direction });
        detransform(draw_scale, ray);
        float best_t = std::numeric_limits<float>::infinity(), t;
        if (intersect(g, ray, interact::scale_x, t, best_t)) { updated_state = interact::scale_x; best_t = t; }
        if (intersect(g, ray, interact::scale_y, t, best_t)) { updated_state = interact::scale_y; best_t = t; }
        if (intersect(g, ray, interact::scale_z, t, best_t)) { updated_state = interact::scale_z; best_t = t; }

        if (g.has_clicked)
        {
            g.gizmos[id].interaction_mode = updated_state;
            if (g.gizmos[id].interaction_mode != interact::none)
            {
                transform(draw_scale, ray);
                g.gizmos[id].original_scale = scale;
                g.gizmos[id].click_offset = p.transform_point(ray.origin + ray.direction*t);
                g.gizmos[id].active = true;
            }
            else g.gizmos[id].active = false;
        }
    }

    if (g.has_released)
    {
        g.gizmos[id].interaction_mode = interact::none;
        g.gizmos[id].active = false;
    }

    if (g.gizmos[id].active)
    {
        switch (g.gizmos[id].interaction_mode)
        {
        case interact::scale_x: axis_scale_dragger(id, g, { 1,0,0 }, center, scale, g.active_state.hotkey_ctrl); break;
        case interact::scale_y: axis_scale_dragger(id, g, { 0,1,0 }, center, scale, g.active_state.hotkey_ctrl); break;
        case interact::scale_z: axis_scale_dragger(id, g, { 0,0,1 }, center, scale, g.active_state.hotkey_ctrl); break;
        }
    }

    float4x4 modelMatrix = p.matrix();
    float4x4 scaleMatrix = scaling_matrix(float3(draw_scale));
    modelMatrix = mul(modelMatrix, scaleMatrix);

    std::vector<interact> draw_components { interact::scale_x, interact::scale_y, interact::scale_z };

    for (auto c : draw_components)
    {
        gizmo_renderable r;
        r.mesh = g.mesh_components[c].mesh;
        r.color = (c == g.gizmos[id].interaction_mode) ? g.mesh_components[c].base_color : g.mesh_components[c].highlight_color;
        for (auto & v : r.mesh.vertices)
        {
            v.position = transform_coord(modelMatrix, v.position); // transform local coordinates into worldspace
            v.normal = transform_vector(modelMatrix, v.normal);
        }
        g.drawlist.push_back(r);
    }
}

//////////////////////////////////
// Public Gizmo Implementations //
//////////////////////////////////

gizmo_context::gizmo_context() { impl.reset(new gizmo_context_impl(this)); };
gizmo_context::~gizmo_context() { }
void gizmo_context::update(const gizmo_application_state & state) { impl->update(state); }
void gizmo_context::draw() { impl->draw(); }
transform_mode gizmo_context::get_mode() const { return impl->mode; }

bool tinygizmo::transform_gizmo(const std::string & name, gizmo_context & g, rigid_transform & t)
{
    bool activated = false;

    if (g.impl->active_state.hotkey_ctrl == true)
    {
        if (g.impl->last_state.hotkey_translate == false && g.impl->active_state.hotkey_translate == true) g.impl->mode = transform_mode::translate;
        else if (g.impl->last_state.hotkey_rotate == false && g.impl->active_state.hotkey_rotate == true) g.impl->mode = transform_mode::rotate;
        else if (g.impl->last_state.hotkey_scale == false && g.impl->active_state.hotkey_scale == true) g.impl->mode = transform_mode::scale;
    }

    if (g.impl->mode == transform_mode::translate) position_gizmo(name, *g.impl, t.orientation, t.position);
    else if (g.impl->mode == transform_mode::rotate) orientation_gizmo(name, *g.impl, t.position, t.orientation);
    else if (g.impl->mode == transform_mode::scale) scale_gizmo(name, *g.impl, t.orientation, t.position, t.scale);

    const interaction_state s = g.impl->gizmos[hash_fnv1a(name)];
    if (s.hover == true || s.active == true) activated = true;

    return activated;
}

///////////////////////////////////////////
//   Shared-Pivot Selection Rotation     //
///////////////////////////////////////////

namespace
{
    const double4x4 selection_identity = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } };
    const float3 selection_axes[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
    const interact selection_rings[3] = { interact::rotate_x, interact::rotate_y, interact::rotate_z };

    bool selection_finite(const float3 & v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
    bool selection_finite(const float4 & v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) && std::isfinite(v.w); }
    bool selection_finite(const float4x4 & m)
    {
        for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r) if (!std::isfinite(m[c][r])) return false;
        return true;
    }

    // Numerical rejection of unstable transforms: the inverse must be finite and the
    // infinity-norm condition number must not exceed 1e8
    bool selection_stable_inverse(const double4x4 & m)
    {
        const double4x4 inv = inverse(m);
        double norm = 0, inv_norm = 0;
        for (int r = 0; r < 4; ++r)
        {
            double row = 0, inv_row = 0;
            for (int c = 0; c < 4; ++c)
            {
                if (!std::isfinite(inv[c][r])) return false;
                row += std::abs(m[c][r]);
                inv_row += std::abs(inv[c][r]);
            }
            norm = std::max(norm, row);
            inv_norm = std::max(inv_norm, inv_row);
        }
        return norm * inv_norm <= 1e8;
    }
    bool selection_stable_inverse(const float4x4 & m) { return selection_stable_inverse(double4x4(m)); }

    // Affine last row within tolerance 1e-6
    bool selection_affine_row(const float4x4 & m)
    {
        return std::abs(m[0][3]) <= 1e-6f && std::abs(m[1][3]) <= 1e-6f && std::abs(m[2][3]) <= 1e-6f && std::abs(m[3][3] - 1.f) <= 1e-6f;
    }

    // One set of the existing three rotation rings, placed by the (shear-free) ring frame
    void selection_draw_rings(gizmo_context::gizmo_context_impl & g, const float4 & frame, const float3 & pivot, const float draw_scale, const int active_axis)
    {
        const rigid_transform pose(frame, pivot);
        const float4x4 model = mul(pose.matrix(), scaling_matrix(float3(draw_scale)));
        for (int i = 0; i < 3; ++i)
        {
            const gizmo_mesh_component & comp = g.mesh_components[selection_rings[i]];
            gizmo_renderable r;
            r.mesh = comp.mesh;
            r.color = (i == active_axis) ? comp.base_color : comp.highlight_color;
            for (auto & v : r.mesh.vertices)
            {
                v.position = transform_coord(model, v.position); // transform local coordinates into worldspace
                v.normal = transform_vector(model, v.normal);
            }
            g.drawlist.push_back(r);
        }
    }

    // Nearest ring actually intersected by the ray; X, Y, Z order resolves equal distances
    int selection_hit_rings(gizmo_context::gizmo_context_impl & g, const float4 & frame, const float3 & pivot, const float draw_scale, float3 & hit_world)
    {
        const rigid_transform pose(frame, pivot);
        auto ray = detransform(pose, { g.active_state.ray_origin, g.active_state.ray_direction });
        detransform(draw_scale, ray);
        float best_t = std::numeric_limits<float>::infinity(), t = 0;
        int best = -1;
        for (int i = 0; i < 3; ++i)
            if (intersect(g, ray, selection_rings[i], t, best_t)) { best = i; best_t = t; }
        if (best < 0) return -1;
        const float3 hit_local = ray.origin + ray.direction * best_t;
        hit_world = pivot + qrot(frame, hit_local * draw_scale);
        return best;
    }
}

selection_feedback tinygizmo::rotate_selection_gizmo(const std::string & name, gizmo_context & context, std::vector<affine_node> & nodes, const std::vector<uint32_t> & selected, const minalg::float3 & world_pivot, const minalg::float4 & frame_orientation, bool cancel)
{
    gizmo_context::gizmo_context_impl & g = *context.impl;
    selection_gizmo_state & st = g.selection_gizmos[hash_fnv1a(name)];
    selection_feedback feedback{ selection_event::idle, 0.0 };

    // Nodes are matched by stable id within this call only; no pointers into caller data are kept
    auto find_node = [&nodes](const uint32_t id) -> affine_node *
    {
        for (affine_node & n : nodes) if (n.id == id) return &n;
        return nullptr;
    };

    if (st.active)
    {
        if (cancel) // Cancel while captured: restore the pressed-time locals and wait for release
        {
            for (size_t i = 0; i < st.edited_ids.size(); ++i)
                if (affine_node * n = find_node(st.edited_ids[i])) n->local = st.original_locals[i];
            st.active = false;
            st.blocked = !g.has_released;
            selection_draw_rings(g, st.frame, st.pivot, st.draw_scale, st.axis);
            feedback.event = selection_event::cancelled;
            feedback.rotation_radians = st.accumulated;
            return feedback;
        }
        if (g.has_released) // Release keeps the last valid preview
        {
            st.active = false;
            selection_draw_rings(g, st.frame, st.pivot, st.draw_scale, st.axis);
            feedback.event = selection_event::committed;
            feedback.rotation_radians = st.accumulated;
            return feedback;
        }

        // Unwrap the signed incremental angle of valid ray/plane intersections around the frozen axis
        const float3 ray_origin = g.active_state.ray_origin, ray_direction = g.active_state.ray_direction;
        bool valid_ray = selection_finite(ray_origin) && selection_finite(ray_direction);
        const float dir_length = valid_ray ? length(ray_direction) : 0.f;
        if (!(dir_length > 0.f)) valid_ray = false; // ray directions need not be unit length but must be nonzero
        if (valid_ray)
        {
            const float denom = dot(st.axis_world, ray_direction / dir_length); // normalized ray/axis plane denominator
            if (std::abs(denom) <= 1e-6f) valid_ray = false;
            else
            {
                const float t = dot(st.pivot - ray_origin, st.axis_world) / dot(st.axis_world, ray_direction);
                float3 arm = (ray_origin + ray_direction * t) - st.pivot;
                arm -= st.axis_world * dot(arm, st.axis_world); // in-plane arm around the frozen axis
                const float arm_length = length(arm);
                if (!(t >= 0.f) || !(arm_length > 1e-6f)) valid_ray = false;
                else
                {
                    const float3 new_arm = arm / arm_length;
                    st.accumulated += std::atan2((double)dot(st.axis_world, cross(st.last_arm, new_arm)), (double)dot(st.last_arm, new_arm));
                    st.last_arm = new_arm;
                }
            }
        }

        if (valid_ray) // The preview is derived afresh from the pressed-time snapshot; invalid rays keep it untouched
        {
            const double snapped = st.snap > 0.f ? std::round(st.accumulated / (double)st.snap) * (double)st.snap : st.accumulated;
            if (snapped == 0.0)
            {
                for (size_t i = 0; i < st.edited_ids.size(); ++i)
                    if (affine_node * n = find_node(st.edited_ids[i])) n->local = st.original_locals[i];
            }
            else
            {
                const double3 pivot_d(st.pivot), axis_d(st.axis_world);
                const double4x4 rotation = mul(translation_matrix(pivot_d), mul(rotation_matrix(rotation_quat(axis_d, snapped)), translation_matrix(-pivot_d)));
                for (size_t i = 0; i < st.edited_ids.size(); ++i)
                    if (affine_node * n = find_node(st.edited_ids[i]))
                        n->local = float4x4(mul(mul(st.inv_parent_worlds[i], rotation), st.original_worlds[i]));
            }
        }

        selection_draw_rings(g, st.frame, st.pivot, st.draw_scale, st.axis);
        feedback.event = selection_event::preview;
        feedback.rotation_radians = st.accumulated;
        return feedback;
    }

    if (st.blocked && g.has_released) st.blocked = false; // recapture allowed only after a release frame

    // Idle-side validation, before any drawing or mutation
    bool valid = true;
    std::map<uint32_t, size_t> index_of;
    for (size_t i = 0; i < nodes.size(); ++i)
    {
        if (nodes[i].id == 0 || index_of.count(nodes[i].id) != 0) { valid = false; continue; }
        index_of[nodes[i].id] = i;
    }
    for (size_t i = 0; i < nodes.size() && valid; ++i)
        if (nodes[i].parent != 0 && index_of.find(nodes[i].parent) == index_of.end()) valid = false;
    for (size_t i = 0; i < nodes.size() && valid; ++i)
    {
        size_t cursor = i;
        bool reaches_world = false;
        for (size_t steps = 0; steps <= nodes.size(); ++steps) // parents exist, so only a cycle never reaches the world
        {
            const uint32_t parent = nodes[cursor].parent;
            if (parent == 0) { reaches_world = true; break; }
            cursor = index_of[parent];
        }
        if (!reaches_world) valid = false;
    }
    std::vector<uint32_t> selection_sorted(selected.begin(), selected.end());
    std::sort(selection_sorted.begin(), selection_sorted.end());
    for (size_t i = 0; i < selection_sorted.size() && valid; ++i)
        if ((i != 0 && selection_sorted[i] == selection_sorted[i - 1]) || index_of.find(selection_sorted[i]) == index_of.end()) valid = false;
    for (size_t i = 0; i < nodes.size() && valid; ++i)
        if (!selection_finite(nodes[i].local) || !selection_affine_row(nodes[i].local) || !selection_stable_inverse(nodes[i].local)) valid = false;

    std::vector<double4x4> worlds(nodes.size(), selection_identity);
    if (valid)
    {
        std::vector<char> computed(nodes.size(), 0);
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            std::vector<size_t> chain;
            size_t cursor = i;
            while (!computed[cursor])
            {
                chain.push_back(cursor);
                const uint32_t parent = nodes[cursor].parent;
                if (parent == 0) break;
                cursor = index_of[parent];
            }
            double4x4 world = computed[cursor] ? worlds[cursor] : selection_identity;
            for (auto it = chain.rbegin(); it != chain.rend(); ++it)
            {
                world = mul(world, double4x4(nodes[*it].local));
                worlds[*it] = world;
                computed[*it] = 1;
            }
        }
        for (size_t i = 0; i < nodes.size() && valid; ++i)
            if (nodes[i].parent != 0 && !selection_stable_inverse(worlds[index_of[nodes[i].parent]])) valid = false;
        if (!selection_finite(frame_orientation) || std::abs(length(frame_orientation) - 1.f) > 1e-5f) valid = false;
        if (!selection_finite(world_pivot)) valid = false;
        if (!std::isfinite(g.active_state.snap_rotation) || g.active_state.snap_rotation < 0.f) valid = false;
    }

    if (!valid)
    {
        feedback.event = selection_event::invalid; // invalid requests leave the nodes unchanged and draw no rings
        feedback.rotation_radians = 0.0;
        return feedback;
    }
    if (selection_sorted.empty()) return feedback; // an empty selection is idle and emits no rings

    const float draw_scale = (g.active_state.screenspace_scale > 0.f) ? scale_screenspace(g, world_pivot, g.active_state.screenspace_scale) : 1.f;
    const float4 frame = normalize(frame_orientation);

    int active_axis = -1;
    if (g.has_clicked && !st.blocked && !cancel)
    {
        float3 hit_world;
        const int axis = selection_hit_rings(g, frame, world_pivot, draw_scale, hit_world);
        if (axis >= 0)
        {
            const float3 axis_world = normalize(qrot(frame, selection_axes[axis]));
            float3 arm = hit_world - world_pivot;
            arm -= axis_world * dot(arm, axis_world);
            const float arm_length = length(arm);
            if (arm_length > 1e-6f)
            {
                // Freeze the ring frame, draw scale, pivot, snap step, selection set and node snapshot
                st.active = true;
                st.axis = axis;
                st.axis_world = axis_world;
                st.pivot = world_pivot;
                st.frame = frame;
                st.draw_scale = draw_scale;
                st.snap = g.active_state.snap_rotation;
                st.accumulated = 0.0;
                st.last_arm = arm / arm_length;
                st.edited_ids.clear();
                st.original_locals.clear();
                st.original_worlds.clear();
                st.inv_parent_worlds.clear();
                for (const uint32_t id : selection_sorted)
                {
                    bool ancestor_selected = false;
                    size_t cursor = index_of[id];
                    while (nodes[cursor].parent != 0)
                    {
                        cursor = index_of[nodes[cursor].parent];
                        if (std::binary_search(selection_sorted.begin(), selection_sorted.end(), nodes[cursor].id)) { ancestor_selected = true; break; }
                    }
                    if (ancestor_selected) continue; // rotated through its selected ancestor exactly once
                    st.edited_ids.push_back(id);
                    st.original_locals.push_back(nodes[index_of[id]].local);
                    st.original_worlds.push_back(worlds[index_of[id]]);
                    const uint32_t parent = nodes[index_of[id]].parent;
                    st.inv_parent_worlds.push_back(parent == 0 ? selection_identity : inverse(worlds[index_of[parent]]));
                }
                active_axis = axis;
                feedback.event = selection_event::preview;
                feedback.rotation_radians = 0.0;
            }
        }
    }

    selection_draw_rings(g, frame, world_pivot, draw_scale, active_axis);
    return feedback;
}