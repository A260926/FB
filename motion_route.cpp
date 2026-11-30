#include "motion_route.h"

#include "character.h"
#include "database.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <cstring>
#include <unordered_map>

namespace motion_route
{
namespace
{

//--------------------------------------
// SE(2) helpers (XZ plane, yaw about +Y using the right-hand rule).
//
// Point action: x' = cos(yaw)x + sin(yaw)z + tx
//               z' = -sin(yaw)x + cos(yaw)z + tz

static inline se2 se2_mul(const se2& a, const se2& b)
{
    se2 r;
    double c = std::cos(a.yaw);
    double s = std::sin(a.yaw);
    r.x = c * b.x + s * b.z + a.x;
    r.z = -s * b.x + c * b.z + a.z;
    r.yaw = a.yaw + b.yaw;
    return r;
}

static inline se2 se2_inv(const se2& a)
{
    // Inverse of (R, t) where R is the yaw matrix above: (R^T, -R^T t).
    double c = std::cos(a.yaw);
    double s = std::sin(a.yaw);
    se2 r;
    r.x = -c * a.x + s * a.z;
    r.z = -s * a.x - c * a.z;
    r.yaw = -a.yaw;
    return r;
}

// Yaw that maps the source root to the positive Z axis (0,0,1).
static inline double root_yaw(const quat& q)
{
    double fx = 2.0 * (double(q.x) * double(q.z) + double(q.w) * double(q.y));
    double fz = 1.0 - 2.0 * (double(q.x) * double(q.x) + double(q.y) * double(q.y));
    return std::atan2(fx, fz);
}

static inline se2 placement_from_root(const vec3& p, const quat& q)
{
    se2 g;
    g.x = double(p.x);
    g.z = double(p.z);
    g.yaw = root_yaw(q);
    return g;
}

static inline bool finite_se2(const se2& a)
{
    return std::isfinite(a.x) && std::isfinite(a.z) && std::isfinite(a.yaw);
}

static inline bool finite_vec3(const vec3& v)
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

static inline bool finite_quat(const quat& q)
{
    return std::isfinite(q.w) && std::isfinite(q.x) &&
           std::isfinite(q.y) && std::isfinite(q.z);
}

//--------------------------------------
// Validated database view

struct frame_info
{
    vec3 root_pos;
    quat root_rot;
    int range = -1;
};

struct model
{
    int H = 0;
    int nbones = 0;
    int nfeatures = 0;

    std::vector<frame_info> frames;
    std::vector<std::vector<int>> succ;    // natural successor (0 or 1 entry)
    std::vector<std::vector<int>> jump_to; // explicit jump destinations

    std::vector<std::vector<double>> feature_cost; // [step][frame]

    // Bone samples for b>0 expressed in the frame's root coordinates:
    // P = R_root^-1 * (global_position - root_position)
    // V = R_root^-1 * global_velocity   (root motion contribution retained)
    std::vector<std::vector<vec3>> bone_p;
    std::vector<std::vector<vec3>> bone_v;
};

static int range_index_for(const std::vector<std::pair<int,int>>& ranges, int f)
{
    for (size_t r = 0; r < ranges.size(); r++)
        if (f >= ranges[r].first && f < ranges[r].second)
            return int(r);
    return -1;
}

static void build_model(model& m, const database& db,
                        const std::vector<std::pair<int,int>>& jumps,
                        const request& req)
{
    int nframes = db.nframes();
    int nbones = db.nbones();

    if (nframes <= 0)
        throw std::invalid_argument("database has no frames");
    if (nbones <= 0 || nbones > 64)
        throw std::invalid_argument("database bone count out of range");
    if (db.bone_velocities.rows != nframes || db.bone_velocities.cols != nbones ||
        db.bone_rotations.rows != nframes || db.bone_rotations.cols != nbones ||
        db.bone_angular_velocities.rows != nframes ||
        db.bone_angular_velocities.cols != nbones ||
        db.bone_parents.size != nbones)
        throw std::invalid_argument("database array dimensions disagree");

    if (db.features.rows != nframes || db.features.cols <= 0 ||
        db.features.cols > 64)
        throw std::invalid_argument("database feature table invalid");
    if (db.features_offset.size != db.features.cols ||
        db.features_scale.size != db.features.cols)
        throw std::invalid_argument("feature offset/scale size mismatch");

    if (db.range_starts.size != db.range_stops.size || db.range_starts.size <= 0)
        throw std::invalid_argument("database ranges invalid");

    if (db.bone_parents(0) != -1)
        throw std::invalid_argument("root bone must have parent -1");
    for (int b = 1; b < nbones; b++)
    {
        int p = db.bone_parents(b);
        if (p < 0 || p >= b)
            throw std::invalid_argument("bone parent must be a smaller index");
    }

    // Ranges: in bounds, positive, non-overlapping.
    std::vector<std::pair<int,int>> ranges;
    for (int r = 0; r < db.nranges(); r++)
    {
        int a = db.range_starts(r);
        int b = db.range_stops(r);
        if (a < 0 || b <= a || b > nframes)
            throw std::invalid_argument("database range invalid");
        ranges.push_back(std::make_pair(a, b));
    }
    std::sort(ranges.begin(), ranges.end());
    for (size_t r = 1; r < ranges.size(); r++)
        if (ranges[r].first < ranges[r - 1].second)
            throw std::invalid_argument("database ranges overlap");

    m.H = int(req.candidates.size());
    if (m.H < 1 || m.H > 16)
        throw std::invalid_argument("candidates length must be 1..16");
    if (int(req.queries.size()) != m.H || int(req.targets.size()) != m.H)
        throw std::invalid_argument("candidates/queries/targets length mismatch");

    m.nbones = nbones;
    m.nfeatures = db.features.cols;

    m.frames.resize(size_t(nframes));
    for (int f = 0; f < nframes; f++)
    {
        frame_info& fi = m.frames[size_t(f)];
        fi.root_pos = db.bone_positions(f, 0);
        fi.root_rot = db.bone_rotations(f, 0);
        if (!finite_vec3(fi.root_pos) || !finite_quat(fi.root_rot))
            throw std::invalid_argument("non-finite root transform");
        fi.range = range_index_for(ranges, f);
    }

    if (req.start_frame < 0 || req.start_frame >= nframes)
        throw std::invalid_argument("start_frame out of bounds");
    if (m.frames[size_t(req.start_frame)].range < 0)
        throw std::invalid_argument("start_frame not inside a range");

    // Candidates: valid frames in ranges, deduplicated.
    for (int t = 0; t < m.H; t++)
    {
        const std::vector<int>& c = req.candidates[size_t(t)];
        if (c.empty() || c.size() > 32)
            throw std::invalid_argument("candidate list must be 1..32");
        for (int f : c)
        {
            if (f < 0 || f >= nframes)
                throw std::invalid_argument("candidate frame out of bounds");
            if (m.frames[size_t(f)].range < 0)
                throw std::invalid_argument("candidate frame not inside a range");
        }
    }

    // Explicit jumps: valid frames in ranges; duplicate pairs collapse.
    std::vector<std::pair<int,int>> jump_pairs;
    for (size_t i = 0; i < jumps.size(); i++)
    {
        int f = jumps[i].first;
        int g = jumps[i].second;
        if (f < 0 || f >= nframes || g < 0 || g >= nframes)
            throw std::invalid_argument("jump frame out of bounds");
        if (m.frames[size_t(f)].range < 0 || m.frames[size_t(g)].range < 0)
            throw std::invalid_argument("jump frame not inside a range");
        jump_pairs.push_back(std::make_pair(f, g));
    }
    std::sort(jump_pairs.begin(), jump_pairs.end());
    jump_pairs.erase(std::unique(jump_pairs.begin(), jump_pairs.end()),
                     jump_pairs.end());

    // Natural edges: only a same-range f -> f+1 tick.
    m.succ.assign(size_t(nframes), std::vector<int>());
    m.jump_to.assign(size_t(nframes), std::vector<int>());
    for (int f = 0; f + 1 < nframes; f++)
        if (m.frames[size_t(f)].range >= 0 &&
            m.frames[size_t(f)].range == m.frames[size_t(f + 1)].range)
            m.succ[size_t(f)].push_back(f + 1);

    // Jump edges: need a real tick to advance the old action. A jump to the
    // same-range natural successor is the natural edge and adds no jump.
    for (size_t i = 0; i < jump_pairs.size(); i++)
    {
        int f = jump_pairs[i].first;
        int g = jump_pairs[i].second;
        if (f + 1 >= nframes) continue; // no tick to advance -> no clamping
        // A jump consumes a tick of the *old* action: if f has no natural
        // successor in its own range, the old action cannot advance and the
        // edge is not allowed (no clamping the last frame).
        if (m.succ[size_t(f)].empty()) continue;
        if (g == f + 1 &&
            m.frames[size_t(f)].range == m.frames[size_t(g)].range)
            continue;
        m.jump_to[size_t(f)].push_back(g);
    }
    for (int f = 0; f < nframes; f++)
    {
        std::vector<int>& j = m.jump_to[size_t(f)];
        std::sort(j.begin(), j.end());
        j.erase(std::unique(j.begin(), j.end()), j.end());
    }

    // Feature scale/offset validity.
    for (int d = 0; d < m.nfeatures; d++)
    {
        double s = db.features_scale(d);
        if (!std::isfinite(s) || s <= 0)
            throw std::invalid_argument("feature scale must be positive and finite");
        if (!std::isfinite(double(db.features_offset(d))))
            throw std::invalid_argument("feature offset must be finite");
    }

    // Per-step feature costs; queries validated here.
    m.feature_cost.assign(size_t(m.H), std::vector<double>());
    for (int t = 0; t < m.H; t++)
    {
        const std::vector<float>& q = req.queries[size_t(t)];
        if (int(q.size()) != m.nfeatures)
            throw std::invalid_argument("query dimension mismatch");
        for (size_t d = 0; d < q.size(); d++)
            if (!std::isfinite(q[d]))
                throw std::invalid_argument("query values must be finite");

        std::vector<double> z(size_t(m.nfeatures));
        for (int d = 0; d < m.nfeatures; d++)
            z[size_t(d)] = (double(q[size_t(d)]) - double(db.features_offset(d))) /
                           double(db.features_scale(d));

        std::vector<double>& table = m.feature_cost[size_t(t)];
        table.assign(size_t(nframes), 0.0);
        for (int f = 0; f < nframes; f++)
        {
            double c = 0;
            for (int d = 0; d < m.nfeatures; d++)
            {
                double fv = db.features(f, d);
                if (!std::isfinite(fv))
                    throw std::invalid_argument("non-finite feature value");
                double diff = z[size_t(d)] - fv;
                c += diff * diff;
            }
            table[size_t(f)] = c;
        }
    }

    // Targets, placement, weights.
    for (int t = 0; t < m.H; t++)
        if (!finite_se2(req.targets[size_t(t)]))
            throw std::invalid_argument("target must be finite");
    if (!finite_se2(req.placement))
        throw std::invalid_argument("start placement must be finite");

    double weights[] = { req.feature_weight, req.position_weight,
                         req.heading_weight, req.seam_position_weight,
                         req.seam_velocity_weight, req.jump_cost };
    for (size_t i = 0; i < sizeof(weights) / sizeof(weights[0]); i++)
        if (!std::isfinite(weights[i]) || weights[i] < 0)
            throw std::invalid_argument("weights must be finite and non-negative");

    // Unit quaternions and finiteness of all motion values.
    for (int f = 0; f < nframes; f++)
    {
        for (int b = 0; b < nbones; b++)
        {
            const quat& q = db.bone_rotations(f, b);
            if (!finite_quat(q))
                throw std::invalid_argument("non-finite bone rotation");
            if (std::fabs(double(quat_length(q)) - 1.0) > 1e-4)
                throw std::invalid_argument("bone rotation not unit length");
            if (!finite_vec3(db.bone_positions(f, b)) ||
                !finite_vec3(db.bone_velocities(f, b)) ||
                !finite_vec3(db.bone_angular_velocities(f, b)))
                throw std::invalid_argument("non-finite bone motion");
        }
    }

    // Root-relative bone samples from upstream FK (b>0).
    m.bone_p.assign(size_t(nframes), std::vector<vec3>());
    m.bone_v.assign(size_t(nframes), std::vector<vec3>());
    for (int f = 0; f < nframes; f++)
    {
        const slice1d<vec3> lp = db.bone_positions(f);
        const slice1d<vec3> lv = db.bone_velocities(f);
        const slice1d<quat> lr = db.bone_rotations(f);
        const slice1d<vec3> la = db.bone_angular_velocities(f);
        const quat root_inv = quat_inv(db.bone_rotations(f, 0));
        const vec3 root_pos = db.bone_positions(f, 0);

        m.bone_p[size_t(f)].assign(size_t(nbones), vec3());
        m.bone_v[size_t(f)].assign(size_t(nbones), vec3());
        for (int b = 1; b < nbones; b++)
        {
            vec3 gp, gv;
            quat gr;
            vec3 ga;
            forward_kinematics_velocity(
                gp, gv, gr, ga, lp, lv, lr, la, db.bone_parents, b);
            m.bone_p[size_t(f)][size_t(b)] = quat_mul_vec3(root_inv, gp - root_pos);
            m.bone_v[size_t(f)][size_t(b)] = quat_mul_vec3(root_inv, gv);
        }
    }
}

//--------------------------------------
// Cost pieces

static inline double target_cost(const se2& root, const se2& target,
                                 double position_weight, double heading_weight)
{
    double dx = root.x - target.x;
    double dz = root.z - target.z;
    double c1 = std::cos(root.yaw);
    double s1 = std::sin(root.yaw);
    double c2 = std::cos(target.yaw);
    double s2 = std::sin(target.yaw);
    double hx = c2 - c1;
    double hz = s2 - s1;
    return position_weight * (dx * dx + dz * dz) +
           heading_weight * (hx * hx + hz * hz);
}

static inline double seam_cost(const model& m, int frame_n, int frame_g,
                               double spw, double svw)
{
    const std::vector<vec3>& pn = m.bone_p[size_t(frame_n)];
    const std::vector<vec3>& pg = m.bone_p[size_t(frame_g)];
    const std::vector<vec3>& vn = m.bone_v[size_t(frame_n)];
    const std::vector<vec3>& vg = m.bone_v[size_t(frame_g)];
    double c = 0;
    for (int b = 1; b < m.nbones; b++)
    {
        vec3 dp = pn[size_t(b)] - pg[size_t(b)];
        c += spw * (double(dp.x) * dp.x + double(dp.y) * dp.y +
                    double(dp.z) * dp.z);
        vec3 dv = vn[size_t(b)] - vg[size_t(b)];
        c += svw * (double(dv.x) * dv.x + double(dv.y) * dv.y +
                    double(dv.z) * dv.z);
    }
    return c;
}

//--------------------------------------
// Search

struct node
{
    double cost = 0;
    int frame = 0;
    se2 placement;
    int prev = -1;
    int depth = 0;
};

struct heap_item
{
    double cost;
    int depth;
    int frame;
    se2 placement;
    int node_id;
};

struct heap_cmp
{
    bool operator()(const heap_item& a, const heap_item& b) const
    {
        if (a.cost != b.cost) return a.cost > b.cost;
        if (a.depth != b.depth) return a.depth > b.depth;
        if (a.frame != b.frame) return a.frame > b.frame;
        if (a.placement.x != b.placement.x) return a.placement.x > b.placement.x;
        if (a.placement.z != b.placement.z) return a.placement.z > b.placement.z;
        return a.placement.yaw > b.placement.yaw;
    }
};

} // namespace

result solve(const database& db,
             const std::vector<std::pair<int,int>>& jumps,
             const request& req)
{
    static const double INF = std::numeric_limits<double>::infinity();

    model m;
    build_model(m, db, jumps, req);

    const int H = m.H;

    // Deduplicated candidates for membership tests (order/dupes are irrelevant
    // to the solution).
    std::vector<std::vector<int>> cand(static_cast<size_t>(H));
    for (int t = 0; t < H; t++)
    {
        cand[size_t(t)] = req.candidates[size_t(t)];
        std::sort(cand[size_t(t)].begin(), cand[size_t(t)].end());
        cand[size_t(t)].erase(
            std::unique(cand[size_t(t)].begin(), cand[size_t(t)].end()),
            cand[size_t(t)].end());
    }

    auto base_cost = [&](int t, int g) -> double {
        return req.feature_weight * m.feature_cost[size_t(t)][size_t(g)];
    };

    // Exact identity of a prefix state. Only bit-identical (depth, frame,
    // placement) states share future costs; differing placements never merge.
    struct state_key
    {
        int depth;
        int frame;
        uint64_t bx;
        uint64_t bz;
        uint64_t by;
    };
    struct state_hash
    {
        size_t operator()(const state_key& k) const
        {
            uint64_t x = uint64_t(uint32_t(k.depth));
            x = x * 0x9e3779b97f4a7c15ULL ^ uint64_t(uint32_t(k.frame));
            x ^= k.bx + 0x9e3779b97f4a7c15ULL + (x << 6) + (x >> 2);
            x ^= k.bz * 0xd6e8feb86659fd93ULL;
            x ^= k.by + 0x9e3779b97f4a7c15ULL + (x << 6) + (x >> 2);
            return size_t(x);
        }
    };
    struct state_eq
    {
        bool operator()(const state_key& a, const state_key& b) const
        {
            return a.depth == b.depth && a.frame == b.frame &&
                   a.bx == b.bx && a.bz == b.bz && a.by == b.by;
        }
    };
    auto make_key = [](int depth, int frame, const se2& a) {
        state_key k;
        k.depth = depth;
        k.frame = frame;
        auto bits = [](double v) -> uint64_t {
            uint64_t u = 0;
            std::memcpy(&u, &v, sizeof(u));
            return u;
        };
        k.bx = bits(a.x);
        k.bz = bits(a.z);
        k.by = bits(a.yaw);
        return k;
    };

    // Best generated chain per state, keyed exactly by (depth, frame,
    // placement): (cost, node id). Used to reject dominated duplicates and to
    // choose the lexicographically smallest chain on equal cost.
    std::unordered_map<state_key, std::pair<double,int>, state_hash, state_eq>
        generated;

    std::vector<node> nodes;
    nodes.push_back(node{0.0, req.start_frame, req.placement, -1, 0});

    std::vector<heap_item> heap;
    auto push = [&](const heap_item& it) {
        heap.push_back(it);
        size_t i = heap.size() - 1;
        heap_cmp cmp;
        while (i > 0)
        {
            size_t p = (i - 1) / 2;
            if (cmp(heap[p], heap[i]))
            {
                std::swap(heap[p], heap[i]);
                i = p;
            }
            else break;
        }
    };
    auto pop = [&]() -> heap_item {
        heap_item top = heap[0];
        heap[0] = heap.back();
        heap.pop_back();
        heap_cmp cmp;
        size_t i = 0;
        while (true)
        {
            size_t l = 2 * i + 1, r = 2 * i + 2, b = i;
            if (l < heap.size() && cmp(heap[b], heap[l])) b = l;
            if (r < heap.size() && cmp(heap[b], heap[r])) b = r;
            if (b == i) break;
            std::swap(heap[i], heap[b]);
            i = b;
        }
        return top;
    };

    {
        heap_item s;
        s.cost = 0; s.depth = 0; s.frame = req.start_frame;
        s.placement = req.placement; s.node_id = 0;
        generated[make_key(0, req.start_frame, req.placement)] =
            std::make_pair(0.0, 0);
        push(s);
    }

    size_t expanded = 0;
    bool budget_hit = false;
    double budget_bound = INF; // smallest cost among unexpanded prefixes

    bool have_route = false;
    double best_cost = INF;
    int best_node = -1;

    std::unordered_map<uint64_t, double> seam_cache;

    auto reconstruct = [&](int id, std::vector<int>& frames,
                           std::vector<se2>& placements) {
        frames.clear();
        placements.clear();
        while (id > 0)
        {
            frames.push_back(nodes[size_t(id)].frame);
            placements.push_back(nodes[size_t(id)].placement);
            id = nodes[size_t(id)].prev;
        }
        std::reverse(frames.begin(), frames.end());
        std::reverse(placements.begin(), placements.end());
    };

    // Whether a new chain (parent_id chain + frame g) is lexicographically
    // smaller than the existing chain ending at existing_id. Both chains are
    // at the same depth.
    auto tie_lex_better = [&](int existing_id, int parent_id, int g) -> bool {
        std::vector<int> old_frames;
        std::vector<se2> old_pl;
        reconstruct(existing_id, old_frames, old_pl);

        std::vector<int> new_frames;
        std::vector<se2> new_pl;
        reconstruct(parent_id, new_frames, new_pl);
        new_frames.push_back(g);

        return new_frames < old_frames;
    };

    while (!heap.empty())
    {
        heap_item it = pop();

        // All remaining prefixes cost at least `it.cost`. Once the incumbent
        // is strictly cheaper, no unseen route can beat (or tie) it.
        if (have_route && it.cost > best_cost)
            break;

        if (expanded >= req.expansion_budget)
        {
            budget_hit = true;
            budget_bound = it.cost;
            break;
        }

        // State already reached with a cheaper (or lexicographically no worse)
        // chain: skip the stale entry. Comparing node ids also drops a heap
        // entry whose equal-cost chain was replaced by a lex-smaller one.
        {
            auto fit = generated.find(make_key(it.depth, it.frame, it.placement));
            if (fit != generated.end() &&
                (it.cost > fit->second.first || it.node_id != fit->second.second))
                continue;
        }

        expanded++;

        // Copy the fields we need: `nodes` may reallocate while expanding.
        const int f = nodes[size_t(it.node_id)].frame;
        const se2 cur_placement = nodes[size_t(it.node_id)].placement;
        const int t = it.depth;

        struct edge { int g; bool jump; };
        std::vector<edge> edges;
        for (size_t k = 0; k < m.succ[size_t(f)].size(); k++)
            edges.push_back(edge{m.succ[size_t(f)][k], false});
        for (size_t k = 0; k < m.jump_to[size_t(f)].size(); k++)
        {
            int g = m.jump_to[size_t(f)][k];
            bool dup = false;
            for (size_t j = 0; j < m.succ[size_t(f)].size(); j++)
                if (m.succ[size_t(f)][j] == g) dup = true;
            if (!dup) edges.push_back(edge{g, true});
        }

        for (size_t e = 0; e < edges.size(); e++)
        {
            int g = edges[e].g;
            bool jump = edges[e].jump;

            if (!std::binary_search(cand[size_t(t)].begin(),
                                    cand[size_t(t)].end(), g))
                continue;

            se2 A;
            double seam = 0;
            if (!jump)
            {
                A = cur_placement;
            }
            else
            {
                int n = f + 1;
                se2 Gn = placement_from_root(m.frames[size_t(n)].root_pos,
                                             m.frames[size_t(n)].root_rot);
                se2 Gg = placement_from_root(m.frames[size_t(g)].root_pos,
                                             m.frames[size_t(g)].root_rot);
                // A' = A * G[n] * inverse(G[g]). The jump's world root equals
                // the old action advanced one tick into frame n.
                A = se2_mul(se2_mul(cur_placement, Gn), se2_inv(Gg));

                uint64_t key = (uint64_t(uint32_t(n)) << 32) | uint32_t(g);
                auto itc = seam_cache.find(key);
                if (itc == seam_cache.end())
                {
                    double c = seam_cost(m, n, g, req.seam_position_weight,
                                         req.seam_velocity_weight);
                    seam_cache.emplace(key, c);
                    seam = c;
                }
                else seam = itc->second;
            }

            se2 Aroot = se2_mul(A, placement_from_root(
                m.frames[size_t(g)].root_pos, m.frames[size_t(g)].root_rot));

            double cost = it.cost + base_cost(t, g);
            cost += target_cost(Aroot, req.targets[size_t(t)],
                                req.position_weight, req.heading_weight);
            if (jump)
                cost += req.jump_cost + seam;

            // Dominated duplicate of an already-generated state. On a cost
            // tie the state must keep the lexicographically smaller chain so
            // that equal-cost routes break ties by frame sequence as required.
            state_key k = make_key(t + 1, g, A);
            auto fit = generated.find(k);
            if (fit != generated.end())
            {
                if (cost > fit->second.first)
                    continue;
                if (cost == fit->second.first && !tie_lex_better(fit->second.second, it.node_id, g))
                    continue;
            }

            int id = int(nodes.size());
            nodes.push_back(node{cost, g, A, it.node_id, t + 1});
            generated[k] = std::make_pair(cost, id);

            if (t + 1 == H)
            {
                // Complete route: retained even if the budget runs out later.
                bool better = false;
                if (!have_route || cost < best_cost) better = true;
                else if (cost == best_cost)
                {
                    std::vector<int> fr, bf;
                    std::vector<se2> fp, bp2;
                    reconstruct(id, fr, fp);
                    reconstruct(best_node, bf, bp2);
                    better = (fr < bf);
                }
                if (better)
                {
                    have_route = true;
                    best_cost = cost;
                    best_node = id;
                }
                continue;
            }

            heap_item child;
            child.cost = cost;
            child.depth = t + 1;
            child.frame = g;
            child.placement = A;
            child.node_id = id;
            push(child);
        }
    }

    result r;
    r.expanded = expanded;

    if (have_route)
    {
        r.has_route = true;
        r.cost = best_cost;
        reconstruct(best_node, r.frames, r.placements);
        r.world_roots.resize(r.frames.size());
        for (size_t i = 0; i < r.frames.size(); i++)
            r.world_roots[i] = se2_mul(
                r.placements[i],
                placement_from_root(m.frames[size_t(r.frames[i])].root_pos,
                                    m.frames[size_t(r.frames[i])].root_rot));
    }
    else
    {
        r.has_route = false;
        r.cost = INF;
    }

    if (!budget_hit)
    {
        // The search drained (or was pruned at the incumbent), so no cheaper
        // route exists. If none exists at all the result is also optimal.
        r.optimal = true;
        r.lower_bound = have_route ? best_cost : INF;
    }
    else
    {
        r.optimal = false;
        // The unexpanded prefix at budget_bound is the cheapest route that is
        // still unexplored; any route extending it cannot cost less. The
        // incumbent is the other candidate for the optimum, so the global
        // lower bound is the minimum of the two.
        double lb = budget_bound;
        if (have_route && best_cost < lb) lb = best_cost;
        if (!std::isfinite(lb)) lb = 0.0;
        r.lower_bound = lb;
    }

    return r;
}

void sample(const database& db,
            int frame,
            se2 placement,
            std::vector<vec3>& model_positions,
            std::vector<quat>& model_rotations)
{
    int nframes = db.nframes();
    int nbones = db.nbones();
    if (nframes <= 0 || nbones <= 0)
        throw std::invalid_argument("invalid database dimensions");
    if (frame < 0 || frame >= nframes)
        throw std::invalid_argument("sample frame out of bounds");
    if (db.bone_positions.rows != nframes || db.bone_positions.cols != nbones ||
        db.bone_rotations.rows != nframes || db.bone_rotations.cols != nbones ||
        db.bone_parents.size != nbones)
        throw std::invalid_argument("invalid database dimensions");
    if (!finite_se2(placement))
        throw std::invalid_argument("sample placement must be finite");
    if (db.bone_parents(0) != -1)
        throw std::invalid_argument("root bone parent invalid");

    // Validate the pose and hierarchy before touching outputs.
    for (int b = 0; b < nbones; b++)
    {
        vec3 p = db.bone_positions(frame, b);
        quat q = db.bone_rotations(frame, b);
        if (!finite_vec3(p) || !finite_quat(q))
            throw std::invalid_argument("non-finite pose");
        if (std::fabs(double(quat_length(q)) - 1.0) > 1e-4)
            throw std::invalid_argument("bone rotation not unit length");
        if (b > 0)
        {
            int par = db.bone_parents(b);
            if (par < 0 || par >= b)
                throw std::invalid_argument("bone parent invalid");
        }
    }

    std::vector<vec3> local_pos(static_cast<size_t>(nbones));
    std::vector<quat> local_rot(static_cast<size_t>(nbones));
    for (int b = 0; b < nbones; b++)
    {
        local_pos[size_t(b)] = db.bone_positions(frame, b);
        local_rot[size_t(b)] = db.bone_rotations(frame, b);
    }

    std::vector<vec3> glob_pos(static_cast<size_t>(nbones));
    std::vector<quat> glob_rot(static_cast<size_t>(nbones));
    forward_kinematics_full(
        slice1d<vec3>(nbones, glob_pos.data()),
        slice1d<quat>(nbones, glob_rot.data()),
        slice1d<vec3>(nbones, local_pos.data()),
        slice1d<quat>(nbones, local_rot.data()),
        db.bone_parents);

    // Apply the placement rigidly to the whole skeleton.
    double c = std::cos(placement.yaw);
    double s = std::sin(placement.yaw);
    quat pl_rot = quat_from_angle_axis(float(placement.yaw), vec3(0, 1, 0));

    std::vector<vec3> out_pos(static_cast<size_t>(nbones));
    std::vector<quat> out_rot(static_cast<size_t>(nbones));
    for (int b = 0; b < nbones; b++)
    {
        vec3 p = glob_pos[size_t(b)];
        double x = c * double(p.x) + s * double(p.z) + placement.x;
        double z = -s * double(p.x) + c * double(p.z) + placement.z;
        out_pos[size_t(b)] = vec3(float(x), p.y, float(z));
        out_rot[size_t(b)] = quat_mul(pl_rot, glob_rot[size_t(b)]);
    }

    model_positions = out_pos;
    model_rotations = out_rot;
}

} // namespace motion_route
