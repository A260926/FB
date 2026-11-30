#include <cmath>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <limits>
#include <stdexcept>
#include <vector>

#include "character.h"
#include "database.h"
#include "motion_route.h"

static bool finite3(const vec3& v)
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

// Program-generated animation: two segments, each a short arc with a turn,
// four bones (root, spine, arm, head) and non-zero rest transforms.
static void build_demo_database(database& db)
{
    const int seg_a_frames = 8;
    const int seg_b_frames = 8;
    const int nframes = seg_a_frames + seg_b_frames;
    const int nbones = 4;

    db.bone_positions.resize(nframes, nbones);
    db.bone_velocities.resize(nframes, nbones);
    db.bone_rotations.resize(nframes, nbones);
    db.bone_angular_velocities.resize(nframes, nbones);
    db.contact_states.resize(nframes, 0);

    db.bone_parents.resize(nbones);
    db.bone_parents(0) = -1;
    db.bone_parents(1) = 0;
    db.bone_parents(2) = 1;
    db.bone_parents(3) = 1;

    db.range_starts.resize(2);
    db.range_stops.resize(2);
    db.range_starts(0) = 0;
    db.range_stops(0) = seg_a_frames;
    db.range_starts(1) = seg_a_frames;
    db.range_stops(1) = nframes;

    for (int f = 0; f < nframes; f++)
    {
        float t = f < seg_a_frames ? float(f) : float(f - seg_a_frames);
        float yaw = f < seg_a_frames ? 0.45f * t : 0.9f + 0.35f * t;
        float x = f < seg_a_frames ? 0.9f * std::sin(0.35f * t)
                                   : 3.0f + 0.8f * std::cos(0.3f * t);
        float z = f < seg_a_frames ? 0.9f * (1.0f - std::cos(0.35f * t))
                                   : 1.5f + 0.7f * std::sin(0.3f * t);

        db.bone_positions(f, 0) = vec3(x, 0, z);
        db.bone_rotations(f, 0) = quat_from_angle_axis(yaw, vec3(0, 1, 0));
        db.bone_velocities(f, 0) = vec3(0.8f * std::cos(0.35f * t),
                                        0,
                                        0.8f * std::sin(0.35f * t));
        db.bone_angular_velocities(f, 0) = vec3(0, 0.35f, 0);

        db.bone_positions(f, 1) = vec3(0, 1.1f, 0);
        db.bone_rotations(f, 1) =
            quat_from_angle_axis(0.2f * std::sin(0.5f * t), vec3(0, 0, 1));
        db.bone_velocities(f, 1) = vec3(0, 0, 0);
        db.bone_angular_velocities(f, 1) = vec3(0, 0, 0);

        db.bone_positions(f, 2) = vec3(0.55f, 0.45f, 0);
        db.bone_rotations(f, 2) =
            quat_from_angle_axis(0.6f * std::sin(0.7f * t), vec3(1, 0, 0));
        db.bone_velocities(f, 2) = vec3(0, 0.2f, 0);
        db.bone_angular_velocities(f, 2) = vec3(0, 0, 0);

        db.bone_positions(f, 3) = vec3(0, 0.35f, 0);
        db.bone_rotations(f, 3) =
            quat_from_angle_axis(0.4f * std::cos(0.6f * t), vec3(0, 1, 0));
        db.bone_velocities(f, 3) = vec3(0, 0, 0);
        db.bone_angular_velocities(f, 3) = vec3(0, 0, 0);
    }

    // Features: root height-ish joint offset and forward speed, normalized by
    // hand. Query values are given in the same raw units.
    const int nfeat = 2;
    db.features.resize(nframes, nfeat);
    db.features_offset.resize(nfeat);
    db.features_scale.resize(nfeat);
    db.features_offset(0) = 0.0f;
    db.features_scale(0) = 1.0f;
    db.features_offset(1) = 0.0f;
    db.features_scale(1) = 1.5f;
    for (int f = 0; f < nframes; f++)
    {
        float t = f < seg_a_frames ? float(f) : float(f - seg_a_frames);
        // A simple normalized stride-phase feature and a speed feature.
        db.features(f, 0) = 0.6f * std::sin(0.4f * t);
        db.features(f, 1) =
            (std::cos(0.35f * t) - 0.0f) / 1.5f; // in normalized units
    }
}

// Small triangle skin: a quad of two triangles, weighted over the four bones.
struct demo_skin
{
    array2d<float> weights;
    array2d<unsigned short> indices;
    array1d<vec3> rest_positions;
    array1d<quat> rest_rotations;
    array1d<vec3> bone_rest_positions;
    array1d<quat> bone_rest_rotations;
    array1d<unsigned short> triangles;
};

static void build_demo_skin(demo_skin& s)
{
    // Quads at different heights attached mostly to the spine/arm/head.
    s.rest_positions.resize(5);
    s.rest_positions(0) = vec3(-0.5f, 0.6f, 0.0f);
    s.rest_positions(1) = vec3(0.5f, 0.6f, 0.0f);
    s.rest_positions(2) = vec3(0.5f, 1.7f, 0.0f);
    s.rest_positions(3) = vec3(-0.5f, 1.7f, 0.0f);
    s.rest_positions(4) = vec3(0.0f, 2.1f, 0.0f);

    s.rest_rotations.resize(4);
    for (int i = 0; i < 4; i++) s.rest_rotations(i) = quat();

    s.bone_rest_positions.resize(4);
    s.bone_rest_rotations.resize(4);
    s.bone_rest_positions(0) = vec3(0, 0, 0);
    s.bone_rest_positions(1) = vec3(0, 1.1f, 0);
    s.bone_rest_positions(2) = vec3(0.55f, 1.55f, 0);
    s.bone_rest_positions(3) = vec3(0, 1.45f, 0);
    s.bone_rest_rotations(0) = quat();
    s.bone_rest_rotations(1) = quat_from_angle_axis(0.1f, vec3(0, 0, 1));
    s.bone_rest_rotations(2) = quat_from_angle_axis(0.2f, vec3(1, 0, 0));
    s.bone_rest_rotations(3) = quat_from_angle_axis(-0.15f, vec3(0, 1, 0));

    const int nv = s.rest_positions.size;
    s.weights.resize(nv, 2);
    s.indices.resize(nv, 2);
    for (int i = 0; i < nv; i++)
    {
        s.weights(i, 0) = 0.6f;
        s.weights(i, 1) = 0.4f;
    }
    s.indices(0, 0) = 1; s.indices(0, 1) = 0;
    s.indices(1, 0) = 1; s.indices(1, 1) = 2;
    s.indices(2, 0) = 1; s.indices(2, 1) = 2;
    s.indices(3, 0) = 1; s.indices(3, 1) = 2;
    s.indices(4, 0) = 3; s.indices(4, 1) = 1;

    s.triangles.resize(9);
    const unsigned short tris[9] = {0, 1, 2, 0, 2, 3, 2, 4, 3};
    for (int i = 0; i < 9; i++) s.triangles(i) = tris[i];
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::fprintf(stderr, "usage: %s <output.svg>\n", argv[0]);
        return 2;
    }
    std::string out_path = argv[1];

    database db;
    build_demo_database(db);

    demo_skin skin;
    build_demo_skin(skin);

    // Four-step route. Step 0 starts inside segment A; the route uses a
    // jump across segments at step 1, then naturally advances in segment B.
    motion_route::request req;
    req.start_frame = 2;
    req.placement.x = 0;
    req.placement.z = 0;
    req.placement.yaw = 0;
    req.candidates = {
        {3},           // step 0: natural tick inside segment A
        {9, 4},        // step 1: jump across segments, or keep walking
        {10},          // step 2: natural tick inside segment B
        {11},          // step 3: natural tick inside segment B
    };
    req.queries = {
        {0.55f, 0.55f},
        {0.40f, 0.75f},
        {0.15f, 0.80f},
        {-0.10f, 0.60f},
    };
    // Targets trace a smooth curve in the XZ plane.
    req.targets.resize(4);
    req.targets[0].x = 0.55;
    req.targets[0].z = 0.45;
    req.targets[0].yaw = 0.40;
    req.targets[1].x = 1.30;
    req.targets[1].z = 1.05;
    req.targets[1].yaw = 0.75;
    req.targets[2].x = 2.05;
    req.targets[2].z = 1.60;
    req.targets[2].yaw = 1.05;
    req.targets[3].x = 2.75;
    req.targets[3].z = 2.05;
    req.targets[3].yaw = 1.30;
    req.feature_weight = 1.0;
    req.position_weight = 1.0;
    req.heading_weight = 0.5;
    req.seam_position_weight = 1.0;
    req.seam_velocity_weight = 0.5;
    req.jump_cost = 0.2;
    req.expansion_budget = 1000;

    const std::vector<std::pair<int,int>> jumps = {{3, 9}};

    motion_route::result route;
    try
    {
        route = motion_route::solve(db, jumps, req);
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "solve failed: %s\n", e.what());
        return 3;
    }

    if (!route.has_route || route.frames.size() != 4 ||
        !std::isfinite(route.cost) || route.cost < 0)
    {
        std::fprintf(stderr, "demo: no valid 4-step route (has=%d n=%zu)\n",
                     route.has_route ? 1 : 0, route.frames.size());
        return 4;
    }

    // Replay: sample the real world skeleton and skin the mesh with the
    // original linear blend skinning routine.
    std::vector<std::vector<vec3>> frames_verts;
    std::vector<vec3> actual_roots;
    for (size_t i = 0; i < route.frames.size(); i++)
    {
        std::vector<vec3> mp;
        std::vector<quat> mq;
        try
        {
            motion_route::sample(db, route.frames[i], route.placements[i], mp, mq);
        }
        catch (const std::exception& e)
        {
            std::fprintf(stderr, "sample failed: %s\n", e.what());
            return 5;
        }
        if (mp.size() != size_t(db.nbones()) || mq.size() != size_t(db.nbones()))
        {
            std::fprintf(stderr, "demo: sample dimensions wrong\n");
            return 5;
        }
        for (size_t b = 0; b < mp.size(); b++)
            if (!finite3(mp[b])) return 6;

        std::vector<vec3> verts(size_t(skin.rest_positions.size));
        linear_blend_skinning_positions(
            slice1d<vec3>(int(verts.size()), verts.data()),
            skin.rest_positions,
            skin.weights, skin.indices,
            skin.bone_rest_positions, skin.bone_rest_rotations,
            slice1d<vec3>(int(mp.size()), mp.data()),
            slice1d<quat>(int(mq.size()), mq.data()));
        for (size_t v = 0; v < verts.size(); v++)
            if (!finite3(verts[v])) return 6;

        frames_verts.push_back(verts);
        actual_roots.push_back(mp[0]);
    }

    // Sanity: the skinned mesh actually deforms between frames.
    bool deformed = false;
    for (size_t i = 1; i < frames_verts.size(); i++)
        for (size_t v = 0; v < frames_verts[i].size(); v++)
            if (length(frames_verts[i][v] - frames_verts[0][v]) > 1e-3f)
                deformed = true;
    if (!deformed)
    {
        std::fprintf(stderr, "demo: skinned mesh did not deform\n");
        return 7;
    }

    // Write SVG.
    const double mL = -3.0, mR = 6.0, mB = -2.0, mT = 6.0;
    const int px = 900, py = 900;
    auto map_x = [&](double x) { return (x - mL) / (mR - mL) * px; };
    auto map_y = [&](double z) { return py - (z - mB) / (mT - mB) * py; };

    std::ofstream out(out_path);
    if (!out)
    {
        std::fprintf(stderr, "cannot open %s\n", out_path.c_str());
        return 8;
    }
    out << std::fixed << std::setprecision(3);
    out << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << px
        << "\" height=\"" << py << "\" viewBox=\"0 0 " << px << " " << py
        << "\">\n";
    out << "<rect x=\"0\" y=\"0\" width=\"100%\" height=\"100%\" fill=\"#11151c\"/>\n";

    // Target trajectory and actual trajectory.
    out << "<polyline fill=\"none\" stroke=\"#4ea1ff\" stroke-width=\"4\" "
           "stroke-dasharray=\"10 6\" points=\"";
    for (size_t i = 0; i < req.targets.size(); i++)
        out << map_x(req.targets[i].x) << "," << map_y(req.targets[i].z) << " ";
    out << "\"/>\n";

    out << "<polyline fill=\"none\" stroke=\"#ffd166\" stroke-width=\"3\" points=\"";
    for (size_t i = 0; i < actual_roots.size(); i++)
        out << map_x(actual_roots[i].x) << "," << map_y(actual_roots[i].z) << " ";
    out << "\"/>\n";

    // Multi-frame skinned outlines as real polygons.
    for (size_t i = 0; i < frames_verts.size(); i++)
    {
        double shade = 0.45 + 0.13 * double(i);
        int r = int(255 * shade), g = int(160 + 60 * shade), b = int(90 + 120 * shade);
        char fill[32];
        std::snprintf(fill, sizeof(fill), "#%02x%02x%02x", r, g, b);
        for (size_t t = 0; t + 2 < size_t(skin.triangles.size); t += 3)
        {
            out << "<polygon fill=\"" << fill << "\" fill-opacity=\"0.30\" "
                   "stroke=\"#f2f4f8\" stroke-width=\"1.5\" points=\"";
            for (int k = 0; k < 3; k++)
            {
                int vi = skin.triangles(t + k);
                out << map_x(frames_verts[i][vi].x) << ","
                    << map_y(frames_verts[i][vi].z) << " ";
            }
            out << "\"/>\n";
        }
        // Root marker.
        out << "<circle cx=\"" << map_x(actual_roots[i].x) << "\" cy=\""
            << map_y(actual_roots[i].z) << "\" r=\"5\" fill=\"#ffd166\"/>\n";
    }
    out << "</svg>\n";
    out.close();

    if (!out)
    {
        std::fprintf(stderr, "failed writing %s\n", out_path.c_str());
        return 9;
    }

    std::printf("route cost=%.4f frames=", route.cost);
    for (size_t i = 0; i < route.frames.size(); i++)
        std::printf("%s%d", i ? "," : "", route.frames[i]);
    std::printf(" optimal=%d expanded=%zu\n", route.optimal ? 1 : 0, route.expanded);
    std::printf("wrote %s with %zu skinned frames\n", out_path.c_str(),
                frames_verts.size());
    std::puts("ROUTE_DEMO_COMPLETE");
    return 0;
}
