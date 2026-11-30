#include "../task_support/check.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

#include "character.h"
#include "database.h"
#include "motion_route.h"

//----------------------------------------------------------------------
// Independent reference implementation used only by the checks.

namespace rtest
{

using std::pair;
using std::vector;

static const double INF = std::numeric_limits<double>::infinity();

struct TSe2
{
    double x = 0;
    double z = 0;
    double yaw = 0;
};

static TSe2 tmul(const TSe2& a, const TSe2& b)
{
    TSe2 r;
    double c = std::cos(a.yaw);
    double s = std::sin(a.yaw);
    r.x = c * b.x + s * b.z + a.x;
    r.z = -s * b.x + c * b.z + a.z;
    r.yaw = a.yaw + b.yaw;
    return r;
}

static TSe2 tinv(const TSe2& a)
{
    TSe2 r;
    double c = std::cos(a.yaw);
    double s = std::sin(a.yaw);
    r.x = -c * a.x + s * a.z;
    r.z = -s * a.x - c * a.z;
    r.yaw = -a.yaw;
    return r;
}

static vec3 tpoint(const TSe2& a, const vec3& p)
{
    double c = std::cos(a.yaw);
    double s = std::sin(a.yaw);
    return vec3(float(c * p.x + s * p.z + a.x), p.y,
                float(-s * p.x + c * p.z + a.z));
}

static motion_route::se2 to_mr(const TSe2& a)
{
    motion_route::se2 r;
    r.x = a.x;
    r.z = a.z;
    r.yaw = a.yaw;
    return r;
}

static TSe2 from_mr(const motion_route::se2& a)
{
    TSe2 r;
    r.x = a.x;
    r.z = a.z;
    r.yaw = a.yaw;
    return r;
}

static bool near(double a, double b, double eps = 1e-6)
{
    return std::fabs(a - b) <= eps * (1.0 + std::fabs(a) + std::fabs(b));
}

static bool nearv(const vec3& a, const vec3& b, double eps = 1e-5)
{
    return near((double)a.x, (double)b.x, eps) &&
           near((double)a.y, (double)b.y, eps) &&
           near((double)a.z, (double)b.z, eps);
}

// Independent forward kinematics (mirrors the upstream definition, but written
// out here so the route math is checked against a second implementation).
struct RefData
{
    // Per frame, per bone: world position/rotation/velocity and (b>0) samples
    // expressed in the frame's root axes.
    vector<vector<vec3>> gp, gv, P, V;
    vector<vector<quat>> gr;
    vector<TSe2> G;
};

static void ref_prepare(const database& db, RefData& d)
{
    int nf = db.nframes();
    int nb = db.nbones();
    d.gp.assign(size_t(nf), vector<vec3>(size_t(nb)));
    d.gv.assign(size_t(nf), vector<vec3>(size_t(nb)));
    d.gr.assign(size_t(nf), vector<quat>(size_t(nb)));
    d.P.assign(size_t(nf), vector<vec3>(size_t(nb)));
    d.V.assign(size_t(nf), vector<vec3>(size_t(nb)));
    d.G.assign(size_t(nf), TSe2());

    for (int f = 0; f < nf; f++)
    {
        vector<vec3> ga(static_cast<size_t>(nb));
        for (int b = 0; b < nb; b++)
        {
            int p = db.bone_parents(b);
            if (p == -1)
            {
                d.gp[size_t(f)][size_t(b)] = db.bone_positions(f, b);
                d.gv[size_t(f)][size_t(b)] = db.bone_velocities(f, b);
                d.gr[size_t(f)][size_t(b)] = db.bone_rotations(f, b);
                ga[size_t(b)] = db.bone_angular_velocities(f, b);
            }
            else
            {
                quat pr = d.gr[size_t(f)][size_t(p)];
                vec3 lp = db.bone_positions(f, b);
                vec3 lv = db.bone_velocities(f, b);
                vec3 lw = db.bone_angular_velocities(f, b);
                d.gp[size_t(f)][size_t(b)] =
                    quat_mul_vec3(pr, lp) + d.gp[size_t(f)][size_t(p)];
                d.gv[size_t(f)][size_t(b)] =
                    d.gv[size_t(f)][size_t(p)] +
                    quat_mul_vec3(pr, lv) +
                    cross(ga[size_t(p)], quat_mul_vec3(pr, lp));
                d.gr[size_t(f)][size_t(b)] =
                    quat_mul(pr, db.bone_rotations(f, b));
                ga[size_t(b)] =
                    quat_mul_vec3(pr, lw) + ga[size_t(p)];
            }
        }

        quat root_inv = quat_inv(d.gr[size_t(f)][0]);
        for (int b = 1; b < nb; b++)
        {
            d.P[size_t(f)][size_t(b)] = quat_mul_vec3(
                root_inv, d.gp[size_t(f)][size_t(b)] - d.gp[size_t(f)][0]);
            d.V[size_t(f)][size_t(b)] = quat_mul_vec3(
                root_inv, d.gv[size_t(f)][size_t(b)]);
        }

        vec3 fwd = quat_mul_vec3(db.bone_rotations(f, 0), vec3(0, 0, 1));
        d.G[size_t(f)].x = (double)d.gp[size_t(f)][0].x;
        d.G[size_t(f)].z = (double)d.gp[size_t(f)][0].z;
        d.G[size_t(f)].yaw = std::atan2((double)fwd.x, (double)fwd.z);
    }
}

static int ref_range(const database& db, int f)
{
    for (int r = 0; r < db.nranges(); r++)
        if (f >= db.range_starts(r) && f < db.range_stops(r))
            return r;
    return -1;
}

static bool ref_natural(const database& db, int f, int g)
{
    return g == f + 1 && f + 1 < db.nframes() &&
           ref_range(db, f) >= 0 && ref_range(db, f) == ref_range(db, g);
}

static bool ref_jump_listed(const vector<pair<int,int>>& jumps, int f, int g)
{
    for (size_t i = 0; i < jumps.size(); i++)
        if (jumps[i].first == f && jumps[i].second == g) return true;
    return false;
}

static double ref_step_cost(
    const database& db, const RefData& rd,
    const motion_route::request& req, const vector<pair<int,int>>& jumps,
    int t, int f, int g, const TSe2& A,
    TSe2& outA, TSe2& outRoot, bool& ok)
{
    ok = false;
    bool natural = ref_natural(db, f, g);
    bool jump = false;
    if (!natural)
    {
        if (!ref_jump_listed(jumps, f, g)) return INF;
        if (f + 1 >= db.nframes()) return INF;
        if (!ref_natural(db, f, f + 1)) return INF; // cannot advance a tick
        jump = true;
    }

    double cost = 0;
    for (int b = 0; b < db.nfeatures(); b++)
    {
        double z = (double(req.queries[size_t(t)][size_t(b)] -
                           (double)db.features_offset(b))) /
                   (double)db.features_scale(b);
        double diff = z - (double)db.features(g, b);
        cost += diff * diff;
    }
    cost *= req.feature_weight;

    TSe2 Ause = A;
    if (jump)
    {
        int n = f + 1;
        Ause = tmul(tmul(A, rd.G[size_t(n)]), tinv(rd.G[size_t(g)]));

        double seam = 0;
        for (int b = 1; b < db.nbones(); b++)
        {
            vec3 dp = rd.P[size_t(n)][size_t(b)] - rd.P[size_t(g)][size_t(b)];
            seam += req.seam_position_weight *
                    ((double)dp.x * dp.x + (double)dp.y * dp.y +
                     (double)dp.z * dp.z);
            vec3 dv = rd.V[size_t(n)][size_t(b)] - rd.V[size_t(g)][size_t(b)];
            seam += req.seam_velocity_weight *
                    ((double)dv.x * dv.x + (double)dv.y * dv.y +
                     (double)dv.z * dv.z);
        }
        cost += req.jump_cost + seam;
    }

    TSe2 Aroot = tmul(Ause, rd.G[size_t(g)]);
    const motion_route::se2& target = req.targets[size_t(t)];
    double dx = Aroot.x - target.x;
    double dz = Aroot.z - target.z;
    double heading = 0;
    double hx = std::cos(target.yaw) - std::cos(Aroot.yaw);
    double hz = std::sin(target.yaw) - std::sin(Aroot.yaw);
    heading = hx * hx + hz * hz;
    cost += req.position_weight * (dx * dx + dz * dz) +
            req.heading_weight * heading;

    outA = Ause;
    outRoot = Aroot;
    ok = true;
    return cost;
}

// Independently evaluate one concrete route (frames only). Also reports the
// placements/world roots the contract prescribes.
static bool ref_eval_route(
    const database& db, const RefData& rd,
    const motion_route::request& req, const vector<pair<int,int>>& jumps,
    const vector<int>& frames, vector<TSe2>& placements, vector<TSe2>& roots,
    double& cost)
{
    placements.clear();
    roots.clear();
    cost = 0;
    TSe2 A;
    A.x = req.placement.x;
    A.z = req.placement.z;
    A.yaw = req.placement.yaw;
    int f = req.start_frame;
    for (int t = 0; t < (int)frames.size(); t++)
    {
        int g = frames[size_t(t)];
        TSe2 outA, outRoot;
        bool ok = false;
        double step = ref_step_cost(db, rd, req, jumps, t, f, g, A,
                                    outA, outRoot, ok);
        if (!ok) return false;
        cost += step;
        A = outA;
        placements.push_back(A);
        roots.push_back(outRoot);
        f = g;
    }
    return true;
}

struct RefBest
{
    bool has = false;
    double cost = INF;
    vector<int> frames;
    vector<TSe2> placements;
    vector<TSe2> roots;
    int routes = 0;
    // For the short-term/ long-term check: minimal first-step cost among
    // complete routes and that route's total.
    bool first_set = false;
    double min_first = INF;
    double min_first_total = INF;
    vector<int> min_first_frames;
};

static void ref_dfs(
    const database& db, const RefData& rd,
    const motion_route::request& req, const vector<pair<int,int>>& jumps,
    int t, int f, const TSe2& A, double cost, double first_cost,
    vector<int>& frames, vector<TSe2>& placements, vector<TSe2>& roots,
    RefBest& out)
{
    int H = (int)req.candidates.size();
    if (t == H)
    {
        out.routes++;
        bool better = false;
        if (!out.has || cost < out.cost) better = true;
        else if (cost == out.cost) better = (frames < out.frames);
        if (better)
        {
            out.has = true;
            out.cost = cost;
            out.frames = frames;
            out.placements = placements;
            out.roots = roots;
        }
        bool fbetter = false;
        if (!out.first_set || first_cost < out.min_first) fbetter = true;
        else if (out.first_set && first_cost == out.min_first &&
                 frames < out.min_first_frames) fbetter = true;
        if (fbetter)
        {
            out.first_set = true;
            out.min_first = first_cost;
            out.min_first_total = cost;
            out.min_first_frames = frames;
        }
        return;
    }

    auto allowed = [&](int g) {
        for (size_t i = 0; i < req.candidates[size_t(t)].size(); i++)
            if (req.candidates[size_t(t)][i] == g) return true;
        return false;
    };

    vector<pair<int,bool>> edges;
    if (f + 1 < db.nframes() && ref_range(db, f) >= 0 &&
        ref_range(db, f) == ref_range(db, f + 1))
        edges.push_back(std::make_pair(f + 1, false));
    if (f + 1 < db.nframes() && ref_range(db, f) >= 0 &&
        ref_range(db, f) == ref_range(db, f + 1))
    {
        for (size_t i = 0; i < jumps.size(); i++)
        {
            if (jumps[i].first != f) continue;
            int g = jumps[i].second;
            if (ref_natural(db, f, g)) continue; // same as the natural edge
            bool dup = false;
            for (size_t k = 0; k < edges.size(); k++)
                if (edges[k].first == g) dup = true;
            if (!dup) edges.push_back(std::make_pair(g, true));
        }
    }

    for (size_t i = 0; i < edges.size(); i++)
    {
        int g = edges[i].first;
        if (!allowed(g)) continue;
        TSe2 outA, outRoot;
        bool ok = false;
        double step = ref_step_cost(db, rd, req, jumps, t, f, g, A,
                                    outA, outRoot, ok);
        if (!ok) continue;
        frames.push_back(g);
        placements.push_back(outA);
        roots.push_back(outRoot);
        ref_dfs(db, rd, req, jumps, t + 1, g, outA, cost + step,
                t == 0 ? step : first_cost, frames, placements, roots, out);
        frames.pop_back();
        placements.pop_back();
        roots.pop_back();
    }
}

//----------------------------------------------------------------------
// Database builders.

static void base_db(database& db, int nf, int nfeat,
                    const vector<pair<int,int>>& ranges)
{
    int nb = 4;
    db.bone_positions.resize(nf, nb);
    db.bone_positions.zero();
    db.bone_velocities.resize(nf, nb);
    db.bone_velocities.zero();
    db.bone_rotations.resize(nf, nb);
    db.bone_angular_velocities.resize(nf, nb);
    db.bone_angular_velocities.zero();
    for (int f = 0; f < nf; f++)
        for (int b = 0; b < nb; b++)
            db.bone_rotations(f, b) = quat();

    db.bone_parents.resize(nb);
    db.bone_parents(0) = -1;
    db.bone_parents(1) = 0;
    db.bone_parents(2) = 1;
    db.bone_parents(3) = 0;

    db.range_starts.resize((int)ranges.size());
    db.range_stops.resize((int)ranges.size());
    for (size_t i = 0; i < ranges.size(); i++)
    {
        db.range_starts((int)i) = ranges[i].first;
        db.range_stops((int)i) = ranges[i].second;
    }

    db.features.resize(nf, nfeat);
    db.features.zero();
    db.features_offset.resize(nfeat);
    db.features_offset.zero();
    db.features_scale.resize(nfeat);
    db.features_scale.set(1.0f);
    db.contact_states.resize(nf, 0);
}

static void default_children(database& db)
{
    for (int f = 0; f < db.nframes(); f++)
    {
        db.bone_positions(f, 1) = vec3(0, 1, 0);
        db.bone_positions(f, 2) = vec3(0, 0.5f, 0);
        db.bone_positions(f, 3) = vec3(0.7f, 0.3f, 0);
    }
}

static void set_root(database& db, int f, float x, float z, float yaw)
{
    db.bone_positions(f, 0) = vec3(x, 0, z);
    db.bone_rotations(f, 0) = quat_from_angle_axis(yaw, vec3(0, 1, 0));
}

static motion_route::request base_req(int H, int start, TSe2 placement)
{
    motion_route::request r;
    r.start_frame = start;
    r.placement.x = placement.x;
    r.placement.z = placement.z;
    r.placement.yaw = placement.yaw;
    r.candidates.assign(size_t(H), vector<int>());
    r.queries.assign(size_t(H), vector<float>());
    r.targets.assign(size_t(H), motion_route::se2());
    r.feature_weight = 1.0;
    r.position_weight = 1.0;
    r.heading_weight = 1.0;
    r.seam_position_weight = 1.0;
    r.seam_velocity_weight = 1.0;
    r.jump_cost = 0.0;
    r.expansion_budget = 100000;
    return r;
}

} // namespace rtest

//----------------------------------------------------------------------
// Placement group

static int case_sample_rigid()
{
    using namespace rtest;
    database db;
    base_db(db, 6, 2, {{0, 3}, {3, 6}});
    default_children(db);
    for (int f = 0; f < 6; f++)
    {
        set_root(db, f, float(f) * 0.4f, float(f) * 0.25f, float(f) * 0.6f);
        db.bone_velocities(f, 1) = vec3(0, 0, 0.5f);
    }

    RefData rd;
    ref_prepare(db, rd);

    TSe2 A;
    A.x = 1.5;
    A.z = -0.7;
    A.yaw = 1.1;

    vector<vec3> mp;
    vector<quat> mq;
    motion_route::sample(db, 2, to_mr(A), mp, mq);

    TASK_CHECK(mp.size() == size_t(db.nbones()));
    TASK_CHECK(mq.size() == size_t(db.nbones()));

    for (int b = 0; b < db.nbones(); b++)
    {
        TASK_CHECK(nearv(mp[size_t(b)], tpoint(A, rd.gp[2][size_t(b)])));
        quat expected = quat_mul(
            quat_from_angle_axis(float(A.yaw), vec3(0, 1, 0)), rd.gr[2][size_t(b)]);
        TASK_CHECK(std::fabs(std::fabs((double)quat_dot(expected, mq[size_t(b)])) - 1.0) < 1e-4);
    }

    // Root maps exactly by the placement.
    TSe2 root = tmul(A, rd.G[2]);
    TASK_CHECK(near((double)mp[0].x, root.x, 1e-5));
    TASK_CHECK(near((double)mp[0].z, root.z, 1e-5));
    TASK_CHECK(near((double)mp[0].y, (double)rd.gp[2][0].y, 1e-6));
    return 0;
}

static int case_sample_segment_end()
{
    using namespace rtest;
    database db;
    base_db(db, 6, 1, {{0, 3}, {3, 6}});
    default_children(db);
    for (int f = 0; f < 6; f++) set_root(db, f, float(f), 0.3f, 0.2f);

    RefData rd;
    ref_prepare(db, rd);

    // Last frame of a segment may be sampled (only solve's edges need a
    // natural successor).
    TSe2 A;
    A.x = -2;
    A.z = 0.5;
    A.yaw = -0.4;
    vector<vec3> mp;
    vector<quat> mq;
    motion_route::sample(db, 2, to_mr(A), mp, mq);
    for (int b = 0; b < db.nbones(); b++)
        TASK_CHECK(nearv(mp[size_t(b)], tpoint(A, rd.gp[2][size_t(b)])));

    // And a frame from a later segment.
    motion_route::sample(db, 5, to_mr(A), mp, mq);
    TASK_CHECK(nearv(mp[0], tpoint(A, rd.gp[5][0])));
    return 0;
}

static int case_sample_failure_unchanged()
{
    using namespace rtest;
    database db;
    base_db(db, 4, 1, {{0, 4}});
    default_children(db);
    for (int f = 0; f < 4; f++) set_root(db, f, float(f), 0, 0);

    vector<vec3> mp(2, vec3(3, 4, 5));
    vector<quat> mq(2, quat(0.5f, 0.5f, 0.5f, 0.5f));

    bool threw = false;
    try { motion_route::sample(db, 7, motion_route::se2{0, 0, 0}, mp, mq); }
    catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);
    TASK_CHECK(mp.size() == 2);
    TASK_CHECK(nearv(mp[0], vec3(3, 4, 5), 1e-6) && nearv(mp[1], vec3(3, 4, 5), 1e-6));
    TASK_CHECK(mq[0].w == 0.5f && mq[1].x == 0.5f);

    // Non-unit quaternion rejected.
    db.bone_rotations(1, 0) = quat(1.1f, 0, 0, 0);
    threw = false;
    try { motion_route::sample(db, 1, motion_route::se2{0, 0, 0}, mp, mq); }
    catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);
    TASK_CHECK(mp.size() == 2 && mp[1].z == 5.0f);

    // Non-finite placement rejected.
    threw = false;
    try { motion_route::sample(db, 1, motion_route::se2{0, 0, 1e308 * 10}, mp, mq); }
    catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);
    return 0;
}

//----------------------------------------------------------------------
// Search group

static int case_search_full_cost()
{
    using namespace rtest;
    database db;
    base_db(db, 8, 2, {{0, 4}, {4, 8}});
    default_children(db);
    for (int f = 0; f < 8; f++)
        set_root(db, f, float(f) * 0.4f, float(f) * 0.35f, float(f) * 0.5f);
    db.contact_states.resize(8, 1);

    db.features_offset(0) = 10;
    db.features_scale(0) = 2.5;
    db.features_offset(1) = -2;
    db.features_scale(1) = 0.5;
    for (int f = 0; f < 8; f++)
    {
        db.features(f, 0) = float(f) * 0.3f - 1.2f;
        db.features(f, 1) = 2.0f - float(f) * 0.25f;
        db.contact_states(f, 0); // no contacts
    }

    motion_route::request req = base_req(3, 0, TSe2{0, 0, 0});
    req.candidates = {{1, 5}, {2, 6}, {3, 7}};
    // Queries are raw units; normalized targets are the features of the
    // intended frames.
    req.queries[0] = {float(10 + 2.5 * (-0.9)), float(-2 + 0.5 * 1.75)};
    req.queries[1] = {float(10 + 2.5 * (-0.3)), float(-2 + 0.5 * 1.25)};
    req.queries[2] = {float(10 + 2.5 * 0.0), float(-2 + 0.5 * 1.0)};
    req.targets[0] = to_mr(TSe2{0.4, 0.7, 0.5});
    req.targets[1] = to_mr(TSe2{1.1, 0.4, 0.9});
    req.targets[2] = to_mr(TSe2{0.6, -0.2, 0.1});
    req.jump_cost = 0.35;
    const vector<pair<int,int>> jumps = {{0, 5}, {1, 6}, {5, 3}};

    RefData rd;
    ref_prepare(db, rd);
    RefBest ref;
    vector<int> fr;
    vector<TSe2> pl, ro;
    ref_dfs(db, rd, req, jumps, 0, req.start_frame,
            TSe2{req.placement.x, req.placement.z, req.placement.yaw},
            0, 0, fr, pl, ro, ref);

    TASK_CHECK(ref.has);
    TASK_CHECK(ref.routes > 1);

    auto r = motion_route::solve(db, jumps, req);
    TASK_CHECK(r.has_route);
    TASK_CHECK(r.optimal);

    TASK_CHECK(near(r.cost, ref.cost, 1e-6));
    TASK_CHECK(r.frames == ref.frames);
    TASK_CHECK(r.lower_bound == r.cost);
    TASK_CHECK(int(r.expanded) > 0);
    TASK_CHECK(r.placements.size() == size_t(3) && r.world_roots.size() == size_t(3));
    for (size_t i = 0; i < 3; i++)
    {
        TASK_CHECK(near(r.placements[i].x, ref.placements[i].x, 1e-6));
        TASK_CHECK(near(r.placements[i].z, ref.placements[i].z, 1e-6));
        TASK_CHECK(near(r.placements[i].yaw, ref.placements[i].yaw, 1e-6));
        TASK_CHECK(near(r.world_roots[i].x, ref.roots[i].x, 1e-6));
        TASK_CHECK(near(r.world_roots[i].z, ref.roots[i].z, 1e-6));
        TASK_CHECK(near(r.world_roots[i].yaw, ref.roots[i].yaw, 1e-6));
    }

    // Inputs are untouched by solve.
    TASK_CHECK(db.features(2, 0) == float(2) * 0.3f - 1.2f);
    TASK_CHECK(req.candidates[0].size() == 2);
    return 0;
}

static int case_search_short_vs_long()
{
    using namespace rtest;
    database db;
    base_db(db, 8, 1, {{0, 4}, {4, 8}});
    default_children(db);
    for (int f = 0; f < 8; f++)
        set_root(db, f, float(f) * 0.2f, float(f) * 0.2f, 0.0f);
    // Make frames 5 and 6 share a root transform so the jump placement is
    // exactly the incoming placement.
    set_root(db, 5, 1.0f, 1.2f, 0.0f);
    set_root(db, 6, 1.0f, 1.2f, 0.0f);

    db.features_offset(0) = 7;
    db.features_scale(0) = 2.5;
    float vals[8] = {0.0f, -0.2f, 1.2f, 1.5f, 0.8f, 0.4f, -0.1f, -0.2f};
    for (int f = 0; f < 8; f++) db.features(f, 0) = vals[f];

    motion_route::request req = base_req(3, 0, TSe2{0.0, 0.0, 0.0});
    req.candidates = {{1, 5}, {2, 6}, {3, 7}};
    // Step 0 prefers frame 1, but the rest of that route is bad. Frame 5 is
    // slightly worse now but frames 6/7 are perfect.
    req.queries[0] = {-0.2f};
    req.queries[1] = {-0.1f};
    req.queries[2] = {-0.2f};
    req.targets[0] = to_mr(TSe2{0.0, 0.0, 0.0});
    req.targets[1] = to_mr(TSe2{1.1, 1.1, 0.0});
    req.targets[2] = to_mr(TSe2{1.3, 1.5, 0.0});
    req.feature_weight = 1.0;
    req.position_weight = 0.05;
    req.heading_weight = 0.05;
    req.jump_cost = 0.0;
    const vector<pair<int,int>> jumps = {{0, 5}};

    RefData rd;
    ref_prepare(db, rd);
    RefBest ref;
    vector<int> fr;
    vector<TSe2> pl, ro;
    ref_dfs(db, rd, req, jumps, 0, 0, TSe2{0, 0, 0}, 0, 0, fr, pl, ro, ref);

    TASK_CHECK(ref.has);
    TASK_CHECK(ref.first_set);
    TASK_CHECK(ref.min_first_frames.size() == 3);
    // The route with the cheapest first step is not the globally best route.
    TASK_CHECK(ref.min_first_total > ref.cost + 1e-6);
    TASK_CHECK(ref.min_first_frames[0] == 1);
    TASK_CHECK(ref.frames[0] == 5);

    auto r = motion_route::solve(db, jumps, req);
    TASK_CHECK(r.has_route && r.optimal);
    TASK_CHECK(near(r.cost, ref.cost, 1e-6));
    TASK_CHECK(r.frames == ref.frames);
    return 0;
}

static int case_search_jump_rotation()
{
    using namespace rtest;
    database db;
    base_db(db, 6, 1, {{0, 3}, {3, 6}});
    default_children(db);
    set_root(db, 0, 0.0f, 0.0f, 0.0f);
    set_root(db, 1, 0.5f, 0.2f, 0.9f);
    set_root(db, 2, 0.8f, -0.4f, 1.4f);
    set_root(db, 3, 0.2f, 0.7f, -0.4f);
    set_root(db, 4, -0.6f, 1.0f, 0.3f);
    set_root(db, 5, 1.2f, 0.1f, 1.9f);
    db.features_offset(0) = 3;
    db.features_scale(0) = 2;
    for (int f = 0; f < 6; f++) db.features(f, 0) = float(f) * 0.2f - 0.5f;

    motion_route::request req = base_req(1, 0, TSe2{1.0, 2.0, 0.3});
    req.candidates = {{3}};
    req.queries[0] = {float(3 + 2 * 0.0f)};
    req.targets[0] = to_mr(TSe2{0.0, 0.0, 0.0});
    req.jump_cost = 0.0;
    const vector<pair<int,int>> jumps = {{0, 3}};

    RefData rd;
    ref_prepare(db, rd);
    vector<int> frames = {3};
    vector<TSe2> pl, ro;
    double ref_cost = 0;
    TASK_CHECK(ref_eval_route(db, rd, req, jumps, frames, pl, ro, ref_cost));

    auto r = motion_route::solve(db, jumps, req);
    TASK_CHECK(r.has_route && r.optimal);
    TASK_CHECK(near(r.cost, ref_cost, 1e-6));
    TASK_CHECK(r.frames == frames);
    TASK_CHECK(r.placements.size() == 1 && r.world_roots.size() == 1);
    TASK_CHECK(near(r.placements[0].yaw, pl[0].yaw, 1e-6));
    TASK_CHECK(near(r.world_roots[0].x, ro[0].x, 1e-6));
    TASK_CHECK(near(r.world_roots[0].z, ro[0].z, 1e-6));

    // The jump world root must equal A*G[natural tick], and A must have
    // rotated: G[n]*inv(G[g]) does not commute with A.
    TSe2 A{1.0, 2.0, 0.3};
    TSe2 world_root = tmul(A, rd.G[1]);
    TASK_CHECK(near(r.world_roots[0].x, world_root.x, 1e-6));
    TASK_CHECK(near(r.world_roots[0].z, world_root.z, 1e-6));
    TASK_CHECK(near(r.world_roots[0].yaw, world_root.yaw, 1e-6));

    TSe2 wrong = tmul(tmul(A, tinv(rd.G[3])), rd.G[1]);
    TASK_CHECK(!near(wrong.x, pl[0].x, 1e-4) ||
               !near(wrong.z, pl[0].z, 1e-4) ||
               !near(wrong.yaw, pl[0].yaw, 1e-4));
    return 0;
}

static int case_search_seam_velocity()
{
    using namespace rtest;
    database db;
    base_db(db, 4, 1, {{0, 4}});
    default_children(db);
    for (int f = 0; f < 4; f++) set_root(db, f, float(f) * 0.6f, 0.0f, 0.0f);

    // Frame 1 is the natural tick used for the seam. Frames 2 and 3 share its
    // root position/rotation so the jump placement is identical, but their
    // bone velocities (and hence the seam) differ.
    for (int b = 0; b < 4; b++)
    {
        db.bone_positions(2, b) = db.bone_positions(1, b);
        db.bone_rotations(2, b) = db.bone_rotations(1, b);
        db.bone_positions(3, b) = db.bone_positions(1, b);
        db.bone_rotations(3, b) = db.bone_rotations(1, b);
    }
    db.bone_velocities(2, 1) = vec3(0.0f, 0, 0);
    db.bone_velocities(3, 1) = vec3(1.0f, 0, 0);

    db.features_offset(0) = 0;
    db.features_scale(0) = 2;
    db.features(0, 0) = 0.2f;
    db.features(1, 0) = 0.2f;
    db.features(2, 0) = 0.5f;
    db.features(3, 0) = 0.0f;

    motion_route::request req = base_req(1, 0, TSe2{0, 0, 0});
    req.candidates = {{2, 3}};
    req.queries[0] = {0.0f}; // normalized 0 matches frame 3 best
    req.targets[0] = to_mr(TSe2{0.0, 0.0, 0.0});
    req.seam_position_weight = 0.0;
    req.seam_velocity_weight = 0.0;
    req.jump_cost = 0.0;
    const vector<pair<int,int>> jumps = {{0, 2}, {0, 3}};

    RefData rd;
    ref_prepare(db, rd);

    auto plain = motion_route::solve(db, jumps, req);
    TASK_CHECK(plain.has_route && plain.optimal);
    vector<int> f3 = {3};
    vector<TSe2> pl3, ro3;
    double c3 = 0;
    TASK_CHECK(ref_eval_route(db, rd, req, jumps, f3, pl3, ro3, c3));
    TASK_CHECK(near(plain.cost, c3, 1e-6));
    TASK_CHECK(plain.frames == f3);

    // Now weight velocity heavily: frame 3's velocity seam must make frame 2
    // cheaper even though frame 3 matches the feature better.
    req.seam_velocity_weight = 60.0;
    auto seamed = motion_route::solve(db, jumps, req);
    vector<int> f2 = {2};
    vector<TSe2> pl2, ro2, pl3w, ro3w;
    double c2 = 0;
    double c3w = 0;
    TASK_CHECK(ref_eval_route(db, rd, req, jumps, f2, pl2, ro2, c2));
    TASK_CHECK(ref_eval_route(db, rd, req, jumps, f3, pl3w, ro3w, c3w));
    TASK_CHECK(seamed.has_route && seamed.optimal);
    TASK_CHECK(seamed.frames == f2);
    TASK_CHECK(near(seamed.cost, c2, 1e-6));
    TASK_CHECK(c2 < c3w);
    return 0;
}

static int case_search_same_frame_placements()
{
    using namespace rtest;
    database db;
    base_db(db, 12, 1, {{0, 4}, {4, 8}, {8, 12}});
    default_children(db);
    for (int f = 0; f < 12; f++)
        set_root(db, f, float(f - 4) * 0.35f, float(f % 5) * 0.26f,
                 (float)(f % 3) * 0.7f - 0.3f);

    db.features_offset(0) = 5;
    db.features_scale(0) = 1.5;
    for (int f = 0; f < 12; f++) db.features(f, 0) = float(f % 5) * 0.2f - 0.4f;

    motion_route::request req = base_req(2, 4, TSe2{0.9, -0.6, 0.25});
    req.candidates = {{5, 10}, {11}};
    req.queries[0] = {float(5 + 1.5 * 0.2f)};
    req.queries[1] = {float(5 + 1.5 * 0.0f)};
    // Both routes end at frame 11 but with different placements; make the
    // route [10, 11] the better one.
    req.targets[0] = to_mr(TSe2{0.0, 0.0, 0.0});
    req.position_weight = 1.0;
    req.heading_weight = 1.0;
    req.jump_cost = 0.1;
    const vector<pair<int,int>> jumps = {{4, 10}, {5, 11}};

    RefData rd;
    ref_prepare(db, rd);
    // Aim step 1's target at the world root of the [10, 11] route so that
    // route is exact for position/heading, while [5, 11] lands elsewhere.
    {
        TSe2 A{req.placement.x, req.placement.z, req.placement.yaw};
        TSe2 A10 = tmul(tmul(A, rd.G[5]), tinv(rd.G[10]));
        TSe2 root = tmul(A10, rd.G[11]);
        req.targets[1].x = root.x;
        req.targets[1].z = root.z;
        req.targets[1].yaw = root.yaw;
    }


    RefBest ref;
    vector<int> fr;
    vector<TSe2> pl, ro;
    ref_dfs(db, rd, req, jumps, 0, req.start_frame,
            TSe2{0.9, -0.6, 0.25}, 0, 0, fr, pl, ro, ref);
    TASK_CHECK(ref.has);

    // The two complete routes reach frame 11 with different placements.
    vector<int> fa = {5, 11};
    vector<TSe2> pla, roa;
    double ca = 0;
    vector<int> fb = {10, 11};
    vector<TSe2> plb, rob;
    double cb = 0;
    bool oka = ref_eval_route(db, rd, req, jumps, fa, pla, roa, ca);
    TASK_CHECK(ref_eval_route(db, rd, req, jumps, fb, plb, rob, cb));


    TASK_CHECK(near(roa[1].x, rob[1].x, 1e-6) == false ||
               near(roa[1].z, rob[1].z, 1e-6) == false ||
               near(roa[1].yaw, rob[1].yaw, 1e-6) == false);
    TASK_CHECK(cb < ca);


    auto r = motion_route::solve(db, jumps, req);
    TASK_CHECK(r.has_route && r.optimal);
    TASK_CHECK(near(r.cost, ref.cost, 1e-6));
    TASK_CHECK(r.frames == ref.frames);
    TASK_CHECK(near(r.placements[1].x, plb[1].x, 1e-6));
    TASK_CHECK(near(r.placements[1].z, plb[1].z, 1e-6));
    TASK_CHECK(near(r.placements[1].yaw, plb[1].yaw, 1e-6));
    return 0;
}

static int case_search_seam_position()
{
    using namespace rtest;
    database db;
    base_db(db, 4, 1, {{0, 4}});
    default_children(db);
    for (int f = 0; f < 4; f++) set_root(db, f, float(f) * 0.5f, 0.0f, 0.0f);

    // Frames 2 and 3 have the same root as frame 1 (so the jump placement is
    // identical) and identical velocities, but differ in a non-root bone's
    // position: frame 3's limb matches frame 1 exactly; frame 2's is offset.
    for (int b = 0; b < 4; b++)
    {
        db.bone_positions(2, b) = db.bone_positions(1, b);
        db.bone_rotations(2, b) = db.bone_rotations(1, b);
        db.bone_velocities(2, b) = db.bone_velocities(1, b);
        db.bone_positions(3, b) = db.bone_positions(1, b);
        db.bone_rotations(3, b) = db.bone_rotations(1, b);
        db.bone_velocities(3, b) = db.bone_velocities(1, b);
    }
    db.bone_positions(2, 2) = db.bone_positions(1, 2) + vec3(0.4f, 0, 0);

    db.features_offset(0) = 0;
    db.features_scale(0) = 1;
    for (int f = 0; f < 4; f++) db.features(f, 0) = 0.5f;

    motion_route::request req = base_req(1, 0, TSe2{0, 0, 0});
    req.candidates = {{2, 3}};
    req.queries[0] = {0.5f};
    req.targets[0] = to_mr(TSe2{0.0, 0.0, 0.0});
    req.seam_position_weight = 0.0;
    req.seam_velocity_weight = 0.0;
    req.jump_cost = 0.0;
    const vector<pair<int,int>> jumps = {{0, 2}, {0, 3}};

    RefData rd;
    ref_prepare(db, rd);

    // Feature/target costs tie; without a seam the two routes are equal and
    // the lexicographic winner is frame 2.
    auto plain = motion_route::solve(db, jumps, req);
    TASK_CHECK(plain.has_route && plain.optimal);
    TASK_CHECK(plain.frames == vector<int>({2}));

    // With a position seam, frame 3 (which matches frame 1's bones) is exact.
    req.seam_position_weight = 20.0;
    auto seamed = motion_route::solve(db, jumps, req);
    vector<int> f3 = {3};
    vector<TSe2> pl3, ro3, pl2, ro2;
    double c3 = 0, c2 = 0;
    TASK_CHECK(ref_eval_route(db, rd, req, jumps, f3, pl3, ro3, c3));
    TASK_CHECK(ref_eval_route(db, rd, req, jumps, {2}, pl2, ro2, c2));
    TASK_CHECK(seamed.has_route && seamed.optimal);
    TASK_CHECK(seamed.frames == f3);
    TASK_CHECK(near(seamed.cost, c3, 1e-6));
    TASK_CHECK(c3 < c2);
    return 0;
}

static int case_search_lex_tie()
{
    using namespace rtest;
    database db;
    base_db(db, 4, 1, {{0, 4}});
    default_children(db);
    for (int f = 0; f < 4; f++) set_root(db, f, float(f), 0, 0);
    // Frames 1 and 2 are identical in every cost-relevant way.
    for (int b = 0; b < 4; b++)
    {
        db.bone_positions(2, b) = db.bone_positions(1, b);
        db.bone_rotations(2, b) = db.bone_rotations(1, b);
        db.bone_velocities(2, b) = db.bone_velocities(1, b);
        db.bone_angular_velocities(2, b) = db.bone_angular_velocities(1, b);
    }
    db.features_offset(0) = 0;
    db.features_scale(0) = 1;
    for (int f = 0; f < 4; f++) db.features(f, 0) = float(f) * 0.1f;

    motion_route::request req = base_req(1, 0, TSe2{0, 0, 0});
    req.candidates = {{1, 2}};
    req.queries[0] = {0.0f};
    req.targets[0] = to_mr(TSe2{1.0, 0.0, 0.0});
    req.jump_cost = 0.0;
    req.seam_position_weight = 0.0;
    req.seam_velocity_weight = 0.0;
    const vector<pair<int,int>> jumps = {{0, 2}};

    auto r = motion_route::solve(db, jumps, req);
    TASK_CHECK(r.has_route && r.optimal);
    TASK_CHECK(r.frames == vector<int>({1}));

    // Duplicate route options never change the answer.
    auto r2 = motion_route::solve(db, {{0, 2}, {0, 2}}, req);
    TASK_CHECK(r2.has_route && r2.optimal);
    TASK_CHECK(r2.cost == r.cost && r2.frames == r.frames);
    TASK_CHECK(r2.expanded == r.expanded);

    req.candidates[0] = {2, 1, 1};
    auto r3 = motion_route::solve(db, jumps, req);
    TASK_CHECK(r3.has_route && r3.optimal && r3.frames == vector<int>({1}));

    // Two-step exact tie: frames 1..4 are bitwise identical, so routes
    // [1,3], [2,3] and [2,4] all cost the same. The lexicographic winner is
    // [1,3].
    database d2;
    base_db(d2, 5, 1, {{0, 5}});
    default_children(d2);
    for (int f = 0; f < 5; f++) set_root(d2, f, 0.0f, 0.0f, 0.0f);
    for (int f = 1; f <= 4; f++)
        for (int b = 0; b < 4; b++)
        {
            d2.bone_positions(f, b) = d2.bone_positions(1, b);
            d2.bone_rotations(f, b) = d2.bone_rotations(1, b);
            d2.bone_velocities(f, b) = d2.bone_velocities(1, b);
            d2.bone_angular_velocities(f, b) = d2.bone_angular_velocities(1, b);
        }
    d2.features_offset(0) = 0;
    d2.features_scale(0) = 1.0f;
    for (int f = 0; f < 5; f++) d2.features(f, 0) = 0.25f;

    motion_route::request q2 = base_req(2, 0, TSe2{0, 0, 0});
    q2.candidates = {{1, 2}, {3, 4}};
    q2.queries[0] = {0.25f};
    q2.queries[1] = {0.25f};
    q2.targets[0] = to_mr(TSe2{0.0, 0.0, 0.0});
    q2.targets[1] = to_mr(TSe2{0.0, 0.0, 0.0});
    q2.jump_cost = 0.0;
    q2.seam_position_weight = 0.0;
    q2.seam_velocity_weight = 0.0;
    const vector<pair<int,int>> jumps2 = {{0, 2}, {1, 3}, {2, 4}};

    RefBest ref2;
    {
        RefData rd2;
        ref_prepare(d2, rd2);
        vector<int> fr2;
        vector<TSe2> pl2, ro2;
        ref_dfs(d2, rd2, q2, jumps2, 0, 0, TSe2{0, 0, 0}, 0, 0, fr2, pl2, ro2, ref2);
    }
    TASK_CHECK(ref2.has);
    TASK_CHECK(ref2.frames == vector<int>({1, 3}));
    auto rr = motion_route::solve(d2, jumps2, q2);
    TASK_CHECK(rr.has_route && rr.optimal);
    TASK_CHECK(rr.frames == vector<int>({1, 3}));
    TASK_CHECK(near(rr.cost, ref2.cost, 1e-6));
    return 0;
}

static int case_search_segment_end()
{
    using namespace rtest;
    database db;
    base_db(db, 8, 1, {{0, 4}, {4, 8}});
    default_children(db);
    for (int f = 0; f < 8; f++) set_root(db, f, float(f), 0, 0);
    db.features_offset(0) = 0;
    db.features_scale(0) = 1;

    // Start on the last frame of the first segment. The old action cannot
    // advance a tick, so the jump must not clamp onto itself.
    motion_route::request req = base_req(1, 3, TSe2{0, 0, 0});
    req.candidates = {{7}};
    req.queries[0] = {0.0f};
    req.targets[0] = to_mr(TSe2{2.0, 0.0, 0.0});
    const vector<pair<int,int>> jumps = {{3, 7}};

    auto r = motion_route::solve(db, jumps, req);
    TASK_CHECK(!r.has_route);
    TASK_CHECK(r.optimal);
    TASK_CHECK(!std::isfinite(r.cost));
    TASK_CHECK(!std::isfinite(r.lower_bound));
    TASK_CHECK(r.expanded == 1);

    // A disconnected graph reported the same way.
    req.candidates[0] = {4};
    auto r2 = motion_route::solve(db, {{3, 4}}, req);
    TASK_CHECK(!r2.has_route && r2.optimal);
    return 0;
}

static int case_search_budget()
{
    using namespace rtest;
    database db;
    base_db(db, 8, 1, {{0, 4}, {4, 8}});
    default_children(db);
    for (int f = 0; f < 8; f++) set_root(db, f, float(f) * 0.3f, 0.0f, 0.1f);
    db.features_offset(0) = 1;
    db.features_scale(0) = 2;
    for (int f = 0; f < 8; f++) db.features(f, 0) = float(f) * 0.2f - 0.7f;

    motion_route::request req = base_req(2, 0, TSe2{0, 0, 0});
    req.candidates = {{1, 5}, {2, 6}};
    req.queries[0] = {float(1 + 2 * (-0.5f))};
    req.queries[1] = {float(1 + 2 * (-0.1f))};
    req.targets[0] = to_mr(TSe2{0.0, 0.0, 0.2});
    req.targets[1] = to_mr(TSe2{1.2, 0.5, 0.0});
    const vector<pair<int,int>> jumps = {{0, 5}, {1, 6}};

    RefData rd;
    ref_prepare(db, rd);
    RefBest ref;
    {
        vector<int> fr;
        vector<TSe2> pl, ro;
        ref_dfs(db, rd, req, jumps, 0, 0, TSe2{0, 0, 0}, 0, 0, fr, pl, ro, ref);
    }
    TASK_CHECK(ref.has);

    // Full budget: exact optimum.
    req.expansion_budget = 1000;
    auto full = motion_route::solve(db, jumps, req);
    TASK_CHECK(full.has_route && full.optimal);
    TASK_CHECK(near(full.cost, ref.cost, 1e-6));
    TASK_CHECK(full.frames == ref.frames);
    TASK_CHECK(full.lower_bound == full.cost);

    // Zero budget: legal, no expansion, honest non-optimal report.
    req.expansion_budget = 0;
    auto zero = motion_route::solve(db, jumps, req);
    TASK_CHECK(!zero.has_route);
    TASK_CHECK(!zero.optimal);
    TASK_CHECK(zero.expanded == 0);
    TASK_CHECK(zero.lower_bound >= 0 && zero.lower_bound <= ref.cost + 1e-12);

    // Budget 1 expands only the start: still no complete route.
    req.expansion_budget = 1;
    auto b1 = motion_route::solve(db, jumps, req);
    TASK_CHECK(!b1.has_route && !b1.optimal && b1.expanded == 1);
    TASK_CHECK(b1.lower_bound <= ref.cost + 1e-12);

    // Budget 2 expands one prefix: at least one complete route is retained,
    // but optimality is not proven and the bound must remain valid.
    req.expansion_budget = 2;
    auto b2 = motion_route::solve(db, jumps, req);
    TASK_CHECK(b2.expanded == 2);
    TASK_CHECK(b2.lower_bound <= ref.cost + 1e-12);
    TASK_CHECK(b2.lower_bound >= 0);
    if (b2.has_route)
    {
        TASK_CHECK(!b2.optimal);
        TASK_CHECK(b2.cost >= ref.cost - 1e-12);
        TASK_CHECK(b2.lower_bound <= b2.cost + 1e-12);
    }

    // A larger budget recomputes from scratch to the same optimum.
    req.expansion_budget = 1000;
    auto full2 = motion_route::solve(db, jumps, req);
    TASK_CHECK(full2.has_route && full2.optimal);
    TASK_CHECK(near(full2.cost, ref.cost, 1e-6));
    TASK_CHECK(full2.frames == ref.frames);
    TASK_CHECK(full2.expanded <= 1000);

    // Sweep every budget from 0 to plenty. Each report must be internally
    // consistent: expansions never exceed the budget; a non-optimal report
    // keeps a valid route (if any) above the true optimum; the lower bound
    // never exceeds the true optimum and never exceeds the retained cost; and
    // once optimal is claimed the cost is exactly the enumerated truth.
    int got_optimal_at = -1;
    for (size_t budget = 0; budget <= 64; budget++)
    {
        req.expansion_budget = budget;
        auto r = motion_route::solve(db, jumps, req);
        TASK_CHECK(r.expanded <= budget);
        TASK_CHECK(r.lower_bound <= ref.cost + 1e-9);
        if (r.has_route)
        {
            TASK_CHECK(r.cost >= ref.cost - 1e-9);
            TASK_CHECK(r.lower_bound <= r.cost + 1e-9);
            if (r.optimal)
            {
                TASK_CHECK(near(r.cost, ref.cost, 1e-6));
                TASK_CHECK(r.frames == ref.frames);
                TASK_CHECK(r.lower_bound == r.cost);
                if (got_optimal_at < 0) got_optimal_at = int(budget);
            }
            else
            {
                TASK_CHECK(r.optimal == false);
            }
        }
        else
        {
            TASK_CHECK(!r.optimal || !std::isfinite(r.cost));
        }
    }
    TASK_CHECK(got_optimal_at >= 0 && size_t(got_optimal_at) <= 64);
    return 0;
}

static int case_search_invalid()
{
    using namespace rtest;
    database db;
    base_db(db, 4, 1, {{0, 4}});
    default_children(db);
    for (int f = 0; f < 4; f++) set_root(db, f, float(f), 0, 0);
    db.features_offset(0) = 0;
    db.features_scale(0) = 1;

    motion_route::request req = base_req(1, 0, TSe2{0, 0, 0});
    req.candidates = {{1}};
    req.queries[0] = {0.0f};
    req.targets[0] = to_mr(TSe2{0.0, 0.0, 0.0});

    auto expect_threw = [&](database& d, motion_route::request& r,
                            const vector<pair<int,int>>& j) {
        bool threw = false;
        try { motion_route::solve(d, j, r); }
        catch (const std::invalid_argument&) { threw = true; }
        return threw;
    };

    // Negative feature scale.
    db.features_scale(0) = -1.0f;
    TASK_CHECK(expect_threw(db, req, {}));
    db.features_scale(0) = 0.0f;
    TASK_CHECK(expect_threw(db, req, {}));
    db.features_scale(0) = 1.0f;

    // Non-unit bone rotation.
    db.bone_rotations(0, 1) = quat(1.2f, 0, 0, 0);
    TASK_CHECK(expect_threw(db, req, {}));
    db.bone_rotations(0, 1) = quat();

    // Negative weight.
    motion_route::request neg = req;
    neg.position_weight = -1.0;
    TASK_CHECK(expect_threw(db, neg, {}));

    // Out-of-range candidate.
    motion_route::request bad = req;
    bad.candidates[0] = {99};
    TASK_CHECK(expect_threw(db, bad, {}));

    // Start frame outside a range.
    motion_route::request sr = req;
    sr.start_frame = 9;
    TASK_CHECK(expect_threw(db, sr, {}));

    // Jump frame out of bounds.
    TASK_CHECK(expect_threw(db, req, {{0, 77}}));

    // Invalid database range.
    db.range_stops(0) = 0;
    TASK_CHECK(expect_threw(db, req, {}));

    // Valid call still works and leaves the database readable.
    db.range_stops(0) = 4;
    auto r = motion_route::solve(db, {}, req);
    TASK_CHECK(r.has_route && r.optimal);
    TASK_CHECK(db.features(3, 0) == 0.0f);
    return 0;
}

//----------------------------------------------------------------------
// Skinning group

static int case_skinning_triangle()
{
    using namespace rtest;
    database db;
    base_db(db, 4, 1, {{0, 4}});
    default_children(db);
    for (int f = 0; f < 4; f++)
    {
        set_root(db, f, float(f) * 0.5f, float(f) * 0.2f, float(f) * 0.4f);
        db.bone_positions(f, 1) = vec3(0.0f, 1.0f, 0.0f);
        db.bone_rotations(f, 1) = quat_from_angle_axis(0.3f, vec3(1, 0, 0));
    }

    // Synthetic triangle with non-zero rest bone transforms.
    vector<vec3> rest_pos = {vec3(0, 0, 0), vec3(1, 0, 0), vec3(0, 1, 0)};
    vector<quat> rest_rot = {quat(), quat_from_angle_axis(0.5f, vec3(0, 0, 1)),
                             quat_from_angle_axis(-0.7f, vec3(1, 0, 0))};
    vector<quat> bone_rest_rot(4, quat());
    vector<vec3> bone_rest_pos(4, vec3());
    bone_rest_pos[1] = vec3(0.0f, 1.0f, 0.0f);
    bone_rest_rot[1] = quat_from_angle_axis(0.2f, vec3(0, 1, 0));
    bone_rest_pos[2] = vec3(0.0f, 1.5f, 0.0f);
    bone_rest_rot[2] = quat_from_angle_axis(-0.4f, vec3(1, 0, 0));

    // Two bones per vertex; weights sum to one.
    int nv = 3;
    int nj = 2;
    array2d<float> weights(nv, nj);
    array2d<unsigned short> indices(nv, nj);
    weights(0, 0) = 0.65f; weights(0, 1) = 0.35f;
    weights(1, 0) = 0.25f; weights(1, 1) = 0.75f;
    weights(2, 0) = 0.5f;  weights(2, 1) = 0.5f;
    indices(0, 0) = 1; indices(0, 1) = 2;
    indices(1, 0) = 1; indices(1, 1) = 2;
    indices(2, 0) = 0; indices(2, 1) = 1;

    TSe2 A{1.3, -0.8, 0.7};
    vector<vec3> mp;
    vector<quat> mq;
    motion_route::sample(db, 2, to_mr(A), mp, mq);

    vector<vec3> vin = rest_pos;
    vector<vec3> vout(3);
    linear_blend_skinning_positions(
        slice1d<vec3>(3, vout.data()),
        slice1d<vec3>(nv, vin.data()),
        weights,
        indices,
        slice1d<vec3>(4, bone_rest_pos.data()),
        slice1d<quat>(4, bone_rest_rot.data()),
        slice1d<vec3>(4, mp.data()),
        slice1d<quat>(4, mq.data()));

    // Independent LBS.
    for (int i = 0; i < nv; i++)
    {
        vec3 sum;
        for (int j = 0; j < nj; j++)
        {
            int b = indices(i, j);
            vec3 p = rest_pos[size_t(i)];
            p = quat_mul_vec3(quat_inv(bone_rest_rot[size_t(b)]),
                              p - bone_rest_pos[size_t(b)]);
            p = quat_mul_vec3(mq[size_t(b)], p) + mp[size_t(b)];
            sum = sum + weights(i, j) * p;
        }
        TASK_CHECK(nearv(vout[size_t(i)], sum, 1e-5));
    }

    // The skinned triangle is not degenerate and moved off the rest triangle.
    vec3 a = vout[1] - vout[0];
    vec3 b = vout[2] - vout[0];
    TASK_CHECK(length(cross(a, b)) > 1e-4f);
    TASK_CHECK(length(vout[0] - rest_pos[0]) > 0.1f);
    return 0;
}

static int case_skinning_rest_bone_rotation()
{
    using namespace rtest;
    database db;
    base_db(db, 3, 1, {{0, 3}});
    default_children(db);
    for (int f = 0; f < 3; f++) set_root(db, f, float(f), 0, 0);

    vector<vec3> rest_pos = {vec3(1, 0, 0)};
    vector<quat> rest_rot = {quat()};
    vector<vec3> bone_rest_pos(4, vec3());
    vector<quat> bone_rest_rot(4, quat());
    bone_rest_pos[1] = vec3(0, 2, 0);
    bone_rest_rot[1] = quat_from_angle_axis(1.0f, vec3(0, 1, 0));

    array2d<float> weights(1, 1);
    array2d<unsigned short> indices(1, 1);
    weights(0, 0) = 1.0f;
    indices(0, 0) = 1;

    TSe2 A{0.5, 0.0, 1.2};
    vector<vec3> mp;
    vector<quat> mq;
    motion_route::sample(db, 1, to_mr(A), mp, mq);

    vector<vec3> vout(1);
    linear_blend_skinning_positions(
        slice1d<vec3>(1, vout.data()),
        slice1d<vec3>(1, rest_pos.data()),
        weights, indices,
        slice1d<vec3>(4, bone_rest_pos.data()),
        slice1d<quat>(4, bone_rest_rot.data()),
        slice1d<vec3>(4, mp.data()),
        slice1d<quat>(4, mq.data()));

    // Manual: rest rotation about +Y by 1 rad moves (1,0,0) to
    // (cos1, 0, -sin1); then placed by A and translated to the bone origin.
    vec3 local = quat_mul_vec3(quat_inv(bone_rest_rot[1]), rest_pos[0] - bone_rest_pos[1]);
    vec3 anim = quat_mul_vec3(mq[1], local) + mp[1];
    TASK_CHECK(nearv(vout[0], anim, 1e-5));

    // sample places the whole skeleton, so the root lands at A applied to the
    // source root (frame 1 has root at (1,0,0)).
    vec3 expect_root = tpoint(A, vec3(1, 0, 0));
    TASK_CHECK(near((double)mp[0].x, (double)expect_root.x, 1e-5));
    TASK_CHECK(near((double)mp[0].z, (double)expect_root.z, 1e-5));
    return 0;
}

static int case_skinning_failure_unchanged()
{
    using namespace rtest;
    database db;
    base_db(db, 3, 1, {{0, 3}});
    default_children(db);
    for (int f = 0; f < 3; f++) set_root(db, f, 0, 0, 0);

    vector<vec3> mp(2, vec3(7, 8, 9));
    vector<quat> mq(2, quat(0.5f, 0.5f, 0.5f, 0.5f));
    bool threw = false;
    try { motion_route::sample(db, 9, motion_route::se2{0, 0, 0}, mp, mq); }
    catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);
    TASK_CHECK(mp.size() == 2 && mp[0].x == 7.0f && mp[1].y == 8.0f);
    TASK_CHECK(mq.size() == 2 && mq[1].w == 0.5f);

    // Non-unit quaternion also leaves the outputs untouched.
    db.bone_rotations(0, 2) = quat(1.3f, 0, 0, 0);
    threw = false;
    try { motion_route::sample(db, 0, motion_route::se2{0, 0, 0}, mp, mq); }
    catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);
    TASK_CHECK(mp.size() == 2 && mp[0].z == 9.0f);
    return 0;
}

//----------------------------------------------------------------------
// Registration

extern const task_case task_cases[] = {
    {"placement", "sample_rigid", case_sample_rigid},
    {"placement", "sample_segment_end", case_sample_segment_end},
    {"placement", "sample_failure_unchanged", case_sample_failure_unchanged},

    {"search", "search_full_cost", case_search_full_cost},
    {"search", "search_short_vs_long", case_search_short_vs_long},
    {"search", "search_jump_rotation", case_search_jump_rotation},
    {"search", "search_seam_velocity", case_search_seam_velocity},
    {"search", "search_seam_position", case_search_seam_position},
    {"search", "search_same_frame_placements", case_search_same_frame_placements},
    {"search", "search_lex_tie", case_search_lex_tie},
    {"search", "search_segment_end", case_search_segment_end},
    {"search", "search_budget", case_search_budget},
    {"search", "search_invalid", case_search_invalid},

    {"skinning", "skinning_triangle", case_skinning_triangle},
    {"skinning", "rest_bone_rotation", case_skinning_rest_bone_rotation},
    {"skinning", "skinning_failure_unchanged", case_skinning_failure_unchanged},
};

extern const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
