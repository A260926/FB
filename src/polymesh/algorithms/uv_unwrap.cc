#include "uv_unwrap.hh"

#include <algorithm>
#include <cmath>
#include <queue>
#include <stdexcept>
#include <string>
#include <utility>

namespace polymesh
{
namespace
{
constexpr double k_pivot_eps = 1e-14;

double sq(double x) { return x * x; }

// ---------------------------------------------------------------------------
// sparse symmetric matrix; only the upper triangle (row <= col) is stored
// ---------------------------------------------------------------------------
struct sparse_matrix
{
    int n = 0;
    std::map<std::pair<int, int>, double> entries;

    void add(int r, int c, double v)
    {
        if (v == 0.0)
            return;
        if (r > c)
            std::swap(r, c);
        entries[{r, c}] += v;
    }

    std::vector<std::vector<int>> adjacency() const
    {
        std::vector<std::vector<int>> adj(n);
        for (auto const& kv : entries)
        {
            auto r = kv.first.first;
            auto c = kv.first.second;
            if (r != c)
            {
                adj[r].push_back(c);
                adj[c].push_back(r);
            }
        }
        for (auto& a : adj)
        {
            std::sort(a.begin(), a.end());
            a.erase(std::unique(a.begin(), a.end()), a.end());
        }
        return adj;
    }
};

// reverse Cuthill-McKee ordering of the matrix graph
std::vector<int> rcm_order(std::vector<std::vector<int>> const& adj)
{
    int const n = (int)adj.size();
    std::vector<int> order;
    order.reserve(n);
    std::vector<char> visited(n, 0);

    for (int start = 0; start < n; ++start)
    {
        if (visited[start])
            continue;
        std::queue<int> q;
        q.push(start);
        visited[start] = 1;
        std::vector<int> component;
        while (!q.empty())
        {
            auto v = q.front();
            q.pop();
            component.push_back(v);

            auto nbrs = adj[v];
            std::sort(nbrs.begin(), nbrs.end(), [&](int a, int b) {
                if (adj[a].size() != adj[b].size())
                    return adj[a].size() < adj[b].size();
                return a < b;
            });
            for (auto u : nbrs)
                if (!visited[u])
                {
                    visited[u] = 1;
                    q.push(u);
                }
        }
        std::reverse(component.begin(), component.end());
        for (auto v : component)
            order.push_back(v);
    }
    return order;
}

// ---------------------------------------------------------------------------
// sparse LDL^T (unit lower triangle) with RCM ordering, left-looking updates
// using a dense scatter vector. Memory is linear in the fill, never n*n.
// ---------------------------------------------------------------------------
struct sparse_ldl
{
    int n = 0;
    std::vector<int> old_to_new; // original index -> factor position
    std::vector<int> new_to_old; // factor position -> original index
    std::vector<double> diag;
    std::vector<std::vector<std::pair<int, double>>> l_cols; // entries below the diagonal, per column

    static sparse_ldl factor(sparse_matrix const& a)
    {
        sparse_ldl f;
        f.n = a.n;
        f.new_to_old = rcm_order(a.adjacency()); // entry p holds the original index at position p
        f.old_to_new.resize(f.n);
        for (auto p = 0; p < f.n; ++p)
            f.old_to_new[f.new_to_old[p]] = p;

        // permuted matrix as full per-column entry lists
        std::vector<std::vector<std::pair<int, double>>> cols(f.n);
        double max_diag = 0.0;
        for (auto const& kv : a.entries)
        {
            auto r = f.old_to_new[kv.first.first];
            auto c = f.old_to_new[kv.first.second];
            if (r > c)
                std::swap(r, c);
            cols[c].push_back({r, kv.second});
            if (r != c)
                cols[r].push_back({c, kv.second}); // lower-triangle counterpart
            if (r == c)
                max_diag = std::max(max_diag, std::abs(kv.second));
        }
        for (auto& col : cols)
            std::sort(col.begin(), col.end());

        auto const tol = k_pivot_eps * std::max(1.0, max_diag);

        f.diag.assign(f.n, 0.0);
        f.l_cols.resize(f.n);
        std::vector<std::vector<std::pair<int, double>>> row_links(f.n);
        std::vector<double> scatter(f.n, 0.0);
        std::vector<int> marks(f.n, -1);
        std::vector<int> touched;

        for (auto j = 0; j < f.n; ++j)
        {
            touched.clear();
            for (auto const& e : cols[j])
            {
                scatter[e.first] = e.second;
                if (marks[e.first] != j)
                {
                    marks[e.first] = j;
                    touched.push_back(e.first);
                }
            }

            // subtract L_{j,k} D_k L^T_{k,:} contributions
            for (auto const& lk : row_links[j])
            {
                auto k = lk.first;
                auto ljk = lk.second;
                scatter[j] -= ljk * f.diag[k] * ljk;
                for (auto const& le : f.l_cols[k])
                {
                    auto i = le.first; // i > k
                    if (i <= j)
                        continue; // past columns; the i == j term is handled above
                    scatter[i] -= ljk * f.diag[k] * le.second;
                    if (marks[i] != j)
                    {
                        marks[i] = j;
                        touched.push_back(i);
                    }
                }
            }

            if (!(scatter[j] > tol))
                throw std::runtime_error("uv_unwrap: reduced conformal system is singular");
            f.diag[j] = scatter[j];

            for (auto i : touched)
            {
                if (i <= j || scatter[i] == 0.0)
                    continue;
                auto v = scatter[i] / f.diag[j];
                f.l_cols[j].push_back({i, v});
                row_links[i].push_back({j, v});
            }
            for (auto i : touched)
                scatter[i] = 0.0;
        }
        return f;
    }

    std::vector<double> solve(std::vector<double> const& b) const
    {
        std::vector<double> z(n);
        for (auto p = 0; p < n; ++p)
            z[p] = b[new_to_old[p]];

        for (auto j = 0; j < n; ++j) // L z = b
            for (auto const& e : l_cols[j])
                z[e.first] -= e.second * z[j];

        for (auto i = 0; i < n; ++i) // D w = z
            z[i] /= diag[i];

        for (auto j = n - 1; j >= 0; --j) // L^T x = w
        {
            auto s = z[j];
            for (auto const& e : l_cols[j])
                s -= e.second * z[e.first];
            z[j] = s;
        }

        std::vector<double> x(n);
        for (auto p = 0; p < n; ++p)
            x[new_to_old[p]] = z[p];
        return x;
    }
};

struct face_dsu
{
    std::vector<int> parent;
    explicit face_dsu(int n) : parent(n)
    {
        for (auto i = 0; i < n; ++i)
            parent[i] = i;
    }
    int find(int x)
    {
        while (parent[x] != x)
        {
            parent[x] = parent[parent[x]];
            x = parent[x];
        }
        return x;
    }
    void unite(int a, int b)
    {
        a = find(a);
        b = find(b);
        if (a != b)
            parent[b] = a;
    }
};
} // namespace

// ---------------------------------------------------------------------------
// per-chart reduced LSCM system
//
// For each triangle, with the area-scaled hat gradients g_k = A * grad lambda_k:
//   r1 = du/dx - dv/dy = (1/A) * sum_k (g_kx * u_k - g_ky * v_k)
//   r2 = du/dy + dv/dx = (1/A) * sum_k (g_ky * u_k + g_kx * v_k)
// E = sum_f A * (r1^2 + r2^2). Pinned vertices are substituted directly, so
// the constraints enter as a modified right-hand side (no penalty terms).
// ---------------------------------------------------------------------------
struct uv_unwrap_session::chart_system
{
    int n_free = 0;
    std::vector<int> free_index; // cut vertex -> free index, -1 if pinned
    std::vector<int> free_vertices;

    struct face_terms
    {
        std::array<int, 3> cut_vertex;
        std::array<int, 3> fv;                 // free index or -1
        std::array<std::array<double, 2>, 3> g; // area * grad lambda in 2D
        double area = 0.0;
    };
    std::vector<face_terms> faces;
    std::map<int, std::array<double, 2>> pin_uv;

    sparse_ldl factor;
    bool factored = false;

    static chart_system build(uv_unwrap_session const& sess,
                              int chart,
                              std::set<int> const& pinned,
                              std::map<int, std::array<double, 2>> const& pin_uv)
    {
        chart_system sys;
        sys.pin_uv = pin_uv;
        sys.free_index.assign((int)sess.m_cut_vertex_src.size(), -1);
        for (auto cv : sess.m_chart_vertices[chart])
            if (!pinned.count(cv))
            {
                sys.free_index[cv] = sys.n_free++;
                sys.free_vertices.push_back(cv);
            }

        sys.faces.reserve(sess.m_chart_faces[chart].size());
        for (auto cf : sess.m_chart_faces[chart])
        {
            face_terms ft{};
            auto const& corners = sess.m_cut_face_corners[cf];
            for (auto k = 0; k < 3; ++k)
            {
                ft.cut_vertex[k] = corners[k];
                ft.fv[k] = sys.free_index[corners[k]];
            }

            // winding-preserving 2D isometry of the source triangle
            auto const& x0 = sess.m_snap_positions[sess.m_cut_vertex_src[corners[0]]];
            auto const& x1 = sess.m_snap_positions[sess.m_cut_vertex_src[corners[1]]];
            auto const& x2 = sess.m_snap_positions[sess.m_cut_vertex_src[corners[2]]];
            auto sub = [](std::array<double, 4> const& a, std::array<double, 4> const& b) {
                return std::array<double, 3>{{a[0] - b[0], a[1] - b[1], a[2] - b[2]}};
            };
            auto e1 = sub(x1, x0);
            auto e2 = sub(x2, x0);
            auto l1 = std::sqrt(sq(e1[0]) + sq(e1[1]) + sq(e1[2]));
            auto dot = e1[0] * e2[0] + e1[1] * e2[1] + e1[2] * e2[2];
            auto cross = std::array<double, 3>{{
                e1[1] * e2[2] - e1[2] * e2[1],
                e1[2] * e2[0] - e1[0] * e2[2],
                e1[0] * e2[1] - e1[1] * e2[0],
            }};
            auto cross_norm = std::sqrt(sq(cross[0]) + sq(cross[1]) + sq(cross[2]));
            std::array<std::array<double, 2>, 3> q{{
                {{0.0, 0.0}},
                {{l1, 0.0}},
                {{dot / l1, cross_norm / l1}},
            }};
            auto const area2 = (q[1][0] - q[0][0]) * (q[2][1] - q[0][1])
                             - (q[2][0] - q[0][0]) * (q[1][1] - q[0][1]);
            ft.area = std::abs(area2) * 0.5;

            for (auto k = 0; k < 3; ++k)
            {
                auto a = (k + 1) % 3;
                auto b = (k + 2) % 3;
                std::array<double, 2> grad{{
                    -(q[b][1] - q[a][1]) / area2,
                     (q[b][0] - q[a][0]) / area2,
                }};
                ft.g[k] = {{ft.area * grad[0], ft.area * grad[1]}};
            }
            sys.faces.push_back(ft);
        }
        return sys;
    }

    // Hessian of the free unknowns (u block first, then v block).
    // Each face contributes B'B; since the canonical sparse storage keeps
    // only the upper triangle, every unordered pair of local unknowns is
    // emitted exactly once (the (b,a) term is its symmetric counterpart).
    sparse_matrix hessian() const
    {
        sparse_matrix h;
        h.n = 2 * n_free;
        if (n_free == 0)
            return h;

        for (auto const& ft : faces)
        {
            int lidx[6];
            double coef[6][2]; // (r1, r2) coefficient before the 1/A weight
            for (auto k = 0; k < 3; ++k)
            {
                if (ft.fv[k] < 0)
                {
                    lidx[k] = -1;
                    lidx[k + 3] = -1;
                }
                else
                {
                    lidx[k] = ft.fv[k];             // u_k
                    lidx[k + 3] = n_free + ft.fv[k]; // v_k
                }
                // r1: u -> gkx, v -> -gky ; r2: u -> gky, v -> gkx
                coef[k][0] = ft.g[k][0];
                coef[k][1] = ft.g[k][1];
                coef[k + 3][0] = -ft.g[k][1];
                coef[k + 3][1] = ft.g[k][0];
            }
            for (auto a = 0; a < 6; ++a)
            {
                if (lidx[a] < 0)
                    continue;
                for (auto b = a; b < 6; ++b)
                {
                    if (lidx[b] < 0)
                        continue;
                    auto v = (coef[a][0] * coef[b][0] + coef[a][1] * coef[b][1]) / ft.area;
                    h.add(lidx[a], lidx[b], v);
                }
            }
        }
        return h;
    }
    // right-hand side for given target UVs of the pinned vertices
    std::vector<double> rhs() const
    {
        std::vector<double> r(2 * n_free, 0.0);
        if (n_free == 0)
            return r;

        for (auto const& ft : faces)
        {
            // constant (pinned) parts of r1 and r2
            double r1c = 0.0, r2c = 0.0;
            for (auto k = 0; k < 3; ++k)
                if (ft.fv[k] < 0)
                {
                    auto const uv = pin_uv.at(ft.cut_vertex[k]);
                    r1c += (ft.g[k][0] * uv[0] - ft.g[k][1] * uv[1]) / ft.area;
                    r2c += (ft.g[k][1] * uv[0] + ft.g[k][0] * uv[1]) / ft.area;
                }
            for (auto k = 0; k < 3; ++k)
            {
                if (ft.fv[k] < 0)
                    continue;
                auto const i = ft.fv[k];
                // d/du_i of A*(r1^2+r2^2) = 2*(gkx*r1 + gky*r2)
                r[i] -= ft.g[k][0] * r1c + ft.g[k][1] * r2c;
                // d/dv_i = 2*(-gky*r1 + gkx*r2)
                r[n_free + i] -= -ft.g[k][1] * r1c + ft.g[k][0] * r2c;
            }
        }
        return r;
    }

    void ensure_factor()
    {
        if (factored)
            return;
        auto h = hessian();
        factor = sparse_ldl::factor(h);
        factored = true;
    }

    // fills u/v for all cut vertices of this chart (pinned and free)
    void solve(std::vector<std::array<double, 2>>& uv) const
    {
        for (auto const& kv : pin_uv)
            uv[kv.first] = kv.second;
        if (n_free == 0)
            return;
        auto x = factor.solve(rhs());
        for (auto i = 0; i < n_free; ++i)
            uv[free_vertices[i]] = {{x[i], x[n_free + i]}};
    }

    // total LSCM energy for a fully specified uv field
    double energy(std::vector<std::array<double, 2>> const& uv) const
    {
        double e = 0.0;
        for (auto const& ft : faces)
        {
            double r1 = 0.0, r2 = 0.0;
            for (auto k = 0; k < 3; ++k)
            {
                auto const& u = uv[ft.cut_vertex[k]];
                r1 += (ft.g[k][0] * u[0] - ft.g[k][1] * u[1]) / ft.area;
                r2 += (ft.g[k][1] * u[0] + ft.g[k][0] * u[1]) / ft.area;
            }
            e += ft.area * (r1 * r1 + r2 * r2);
        }
        return e;
    }
};

// ===========================================================================
// construction / snapshot
// ===========================================================================
uv_unwrap_session::uv_unwrap_session(Mesh const& mesh,
                                     vertex_attribute<std::array<double, 4>> const& positions,
                                     halfedge_attribute<std::array<double, 3>> const& normals)
{
    snapshot_mesh(mesh, positions, normals);
    validate_source();
}

uv_unwrap_session::~uv_unwrap_session() = default;

void uv_unwrap_session::snapshot_mesh(Mesh const& mesh,
                                      vertex_attribute<std::array<double, 4>> const& positions,
                                      halfedge_attribute<std::array<double, 3>> const& normals)
{
    auto const ll = low_level_api(mesh);
    m_src_vertex_slots = ll.size_all_vertices();
    m_src_face_slots = ll.size_all_faces();
    m_src_halfedge_slots = ll.size_all_halfedges();
    m_src_edge_slots = ll.size_all_edges();

    m_snap_to.resize(m_src_halfedge_slots);
    m_snap_face.resize(m_src_halfedge_slots);
    m_snap_next.resize(m_src_halfedge_slots);
    m_snap_face_he.resize(m_src_face_slots);
    m_snap_outgoing.resize(m_src_vertex_slots);
    m_vertex_removed.resize(m_src_vertex_slots);
    m_face_removed.resize(m_src_face_slots);
    m_halfedge_removed.resize(m_src_halfedge_slots);

    for (auto v = 0; v < m_src_vertex_slots; ++v)
    {
        auto vi = vertex_index(v);
        m_vertex_removed[v] = ll.is_removed(vi) ? 1 : 0;
        m_snap_outgoing[v] = ll.outgoing_halfedge_of(vi);
        if (!m_vertex_removed[v])
            m_valid_vertices.push_back(v);
    }
    for (auto f = 0; f < m_src_face_slots; ++f)
    {
        auto fi = face_index(f);
        m_face_removed[f] = ll.is_removed(fi) ? 1 : 0;
        m_snap_face_he[f] = ll.halfedge_of(fi);
        if (!m_face_removed[f])
            m_valid_faces.push_back(f);
    }
    for (auto h = 0; h < m_src_halfedge_slots; ++h)
    {
        auto hi = halfedge_index(h);
        m_halfedge_removed[h] = ll.is_removed(hi) ? 1 : 0;
        if (m_halfedge_removed[h])
        {
            m_snap_to[h] = vertex_index::invalid;
            m_snap_face[h] = face_index::invalid;
            m_snap_next[h] = halfedge_index::invalid;
        }
        else
        {
            m_snap_to[h] = ll.to_vertex_of(hi);
            m_snap_face[h] = ll.face_of(hi);
            m_snap_next[h] = ll.next_halfedge_of(hi);
            if (!ll.is_boundary(hi))
            {
                // no-op; face already stored
            }
        }
    }

    m_snap_positions.resize(m_src_vertex_slots);
    for (auto v : m_valid_vertices)
        m_snap_positions[v] = positions[vertex_index(v)];

    m_snap_normals.resize(m_src_halfedge_slots);
    for (auto h = 0; h < m_src_halfedge_slots; ++h)
        if (!m_halfedge_removed[h])
            m_snap_normals[h] = normals[halfedge_index(h)];
}

void uv_unwrap_session::validate_source() const
{
    auto fail = [](char const* msg) { throw std::invalid_argument(msg); };

    for (auto v : m_valid_vertices)
        for (auto c = 0; c < 4; ++c)
            if (!std::isfinite(m_snap_positions[v][c]))
                fail("uv_unwrap: non-finite position");

    for (auto f : m_valid_faces)
    {
        auto h0 = m_snap_face_he[f].value;
        auto h1 = m_snap_next[h0].value;
        auto h2 = m_snap_next[h1].value;
        if (m_snap_next[h2].value != h0 || h0 == h1 || h1 == h2 || h0 == h2)
            fail("uv_unwrap: source faces must be triangles");

        int vs[3] = {src_to_vertex(h0), src_to_vertex(h1), src_to_vertex(h2)};
        if (vs[0] == vs[1] || vs[1] == vs[2] || vs[0] == vs[2])
            fail("uv_unwrap: degenerate triangle face");

        // oriented 2-manifold: every interior edge is shared by exactly two
        // faces with opposite halfedge directions
        int hs[3] = {h0, h1, h2};
        for (auto h : hs)
        {
            auto oh = opposite_of(h);
            if (oh < 0 || oh >= m_src_halfedge_slots || m_halfedge_removed[oh])
                fail("uv_unwrap: non-manifold halfedge pairing");
            auto oface = m_snap_face[oh].value;
            if (oface >= 0 && oface == f)
                fail("uv_unwrap: face uses both sides of an edge");
        }

        // finite, non-degenerate 3D geometry
        auto const& p0 = m_snap_positions[vs[0]];
        auto const& p1 = m_snap_positions[vs[1]];
        auto const& p2 = m_snap_positions[vs[2]];
        double e1[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
        double e2[3] = {p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
        double cx = e1[1] * e2[2] - e1[2] * e2[1];
        double cy = e1[2] * e2[0] - e1[0] * e2[2];
        double cz = e1[0] * e2[1] - e1[1] * e2[0];
        if (sq(cx) + sq(cy) + sq(cz) <= 0.0)
            fail("uv_unwrap: degenerate triangle geometry");
    }

    // manifold vertex links: an interior vertex must have one closed fan,
    // a boundary vertex exactly one fan boundary arc. Vertices that are not
    // incident to any face (isolated points and dangling wire edges) are
    // kept as-is and only checked for a consistent halfedge cycle.
    for (auto v : m_valid_vertices)
    {
        auto out = m_snap_outgoing[v].value;
        if (out < 0)
            continue; // isolated vertex
        if (m_halfedge_removed[out])
            fail("uv_unwrap: vertex points at removed halfedge");

        auto has_face = false;
        auto walked = 0;
        auto h = out;
        std::vector<char> boundary_flags;
        do
        {
            auto const is_boundary = src_boundary_he(h);
            boundary_flags.push_back(is_boundary ? 1 : 0);
            if (!is_boundary)
                has_face = true;
            auto oh = opposite_of(h);
            auto nh = m_snap_next[oh].value;
            // nh is the next outgoing halfedge of v, so its from-vertex
            // (the to-vertex of its opposite) must be v
            if (nh < 0 || m_halfedge_removed[nh] || src_to_vertex(opposite_of(nh)) != v)
                fail("uv_unwrap: broken vertex fan");
            h = nh;
            ++walked;
            if (walked > m_src_halfedge_slots)
                fail("uv_unwrap: non-manifold vertex fan");
        } while (h != out);

        // boundary edges of a face vertex must form a single contiguous block
        if (has_face)
        {
            auto blocks = 0;
            for (std::size_t i = 0; i < boundary_flags.size(); ++i)
            {
                auto prev = boundary_flags[(i + boundary_flags.size() - 1) % boundary_flags.size()];
                if (boundary_flags[i] && !prev)
                    ++blocks;
            }
            if (blocks > 1)
                fail("uv_unwrap: non-manifold boundary vertex");
        }
    }
}

// ===========================================================================
// seam cutting
// ===========================================================================
void uv_unwrap_session::clear_cache()
{
    m_cache.clear();
}

void uv_unwrap_session::set_seams(std::vector<int> const& edge_slots)
{
    std::set<int> requested;
    for (auto e : edge_slots)
    {
        if (e < 0 || e >= m_src_edge_slots)
            throw std::invalid_argument("uv_unwrap: seam edge slot out of range");
        if (m_halfedge_removed[2 * e])
            throw std::invalid_argument("uv_unwrap: seam references a removed edge");
        requested.insert(e);
    }

    // boundary edges cannot be seams
    std::set<int> seams;
    for (auto e : requested)
    {
        if (m_snap_face[2 * e].value >= 0 && m_snap_face[2 * e + 1].value >= 0)
            seams.insert(e);
    }

    // build the cut into local arrays first; only commit on full success
    rebuild_cut(seams); // throws invalid_argument on a non-disk result

    m_has_seams = true;
    clear_cache();
}

void uv_unwrap_session::rebuild_cut(std::set<int> const& seam_edges)
{
    int const n_faces = (int)m_valid_faces.size();

    // one corner id per face corner
    std::vector<int> corner_face(3 * n_faces);
    std::vector<int> corner_src_he(3 * n_faces);
    std::vector<int> corner_src_vertex(3 * n_faces);
    for (auto fi = 0; fi < n_faces; ++fi)
    {
        auto sf = m_valid_faces[fi];
        auto h = m_snap_face_he[sf].value;
        for (auto k = 0; k < 3; ++k)
        {
            auto c = 3 * fi + k;
            corner_face[c] = fi;
            corner_src_he[c] = h;
            corner_src_vertex[c] = src_to_vertex(h);
            h = m_snap_next[h].value;
        }
    }

    // merge corners across non-seam interior edges
    face_dsu dsu(3 * n_faces);
    std::vector<char> edge_is_seam(m_src_edge_slots, 0);
    for (auto e : seam_edges)
        edge_is_seam[e] = 1;

    // source face slot -> compact local face index
    std::vector<int> face_local(m_src_face_slots, -1);
    for (auto fi = 0; fi < n_faces; ++fi)
        face_local[m_valid_faces[fi]] = fi;

    auto find_corner = [&](int he) {
        auto f = m_snap_face[he].value;
        auto fi = face_local[f];
        auto hh = m_snap_face_he[f].value;
        for (auto k = 0; k < 3; ++k)
        {
            if (hh == he)
                return 3 * fi + k;
            hh = m_snap_next[hh].value;
        }
        return -1;
    };

    for (auto h = 0; h < m_src_halfedge_slots; ++h)
    {
        if (m_halfedge_removed[h] || src_boundary_he(h))
            continue;
        auto oh = opposite_of(h);
        // only interior edges join two face corners; boundary edges are cut
        if (src_boundary_he(oh))
            continue;
        auto e = h >> 1;
        if (edge_is_seam[e])
            continue;
        // corner at h is the face corner whose vertex_to is h.to;
        // the matching corner across the edge is the opposite halfedge's
        // prev corner (same geometric vertex).
        auto c0 = find_corner(h);
        auto prev_oh = m_snap_next[m_snap_next[oh].value].value; // prev of oh
        auto c1 = find_corner(prev_oh);
        if (c0 < 0 || c1 < 0 || corner_src_vertex[c0] != corner_src_vertex[c1])
            throw std::invalid_argument("uv_unwrap: internal cut bookkeeping error");
        dsu.unite(c0, c1);
    }

    // assign compact cut vertex ids
    std::vector<int> corner_cut_vertex(3 * n_faces, -1);
    std::vector<int> cut_vertex_src;
    for (auto c = 0; c < 3 * n_faces; ++c)
    {
        auto root = dsu.find(c);
        if (corner_cut_vertex[root] < 0)
        {
            corner_cut_vertex[root] = (int)cut_vertex_src.size();
            cut_vertex_src.push_back(corner_src_vertex[root]);
        }
        corner_cut_vertex[c] = corner_cut_vertex[root];
    }
    int const n_cut_vertices = (int)cut_vertex_src.size();

    // every valid source vertex that is not part of any face (isolated
    // points, or vertices left on dangling wire edges after face removal)
    // survives exactly once as an isolated output vertex
    std::vector<char> vertex_has_face(m_src_vertex_slots, 0);
    for (auto c = 0; c < 3 * n_faces; ++c)
        vertex_has_face[corner_src_vertex[c]] = 1;
    std::vector<int> isolated_src;
    for (auto v : m_valid_vertices)
        if (!vertex_has_face[v])
            isolated_src.push_back(v);
    std::vector<int> isolated_cut;
    isolated_cut.reserve(isolated_src.size());
    for (auto v : isolated_src)
    {
        isolated_cut.push_back((int)cut_vertex_src.size());
        cut_vertex_src.push_back(v);
    }

    // ---- construct the actual output mesh ----
    auto mesh = Mesh::create();
    auto ll = low_level_api(*mesh);
    ll.reserve_vertices(n_cut_vertices + (int)isolated_cut.size());
    ll.reserve_faces(n_faces);
    ll.reserve_halfedges(2 * (3 * n_faces)); // upper bound

    std::vector<vertex_index> out_vertex(cut_vertex_src.size());
    for (auto i = 0u; i < out_vertex.size(); ++i)
        out_vertex[i] = ll.add_vertex();

    std::vector<face_index> out_face(n_faces);
    std::vector<std::array<int, 3>> out_face_corners(n_faces);
    std::vector<int> out_face_src(n_faces);
    for (auto fi = 0; fi < n_faces; ++fi)
    {
        vertex_index vs[3];
        for (auto k = 0; k < 3; ++k)
        {
            auto cv = corner_cut_vertex[3 * fi + k];
            vs[k] = out_vertex[cv];
            out_face_corners[fi][k] = cv;
        }
        out_face[fi] = ll.add_face(vs, 3);
        out_face_src[fi] = m_valid_faces[fi];
    }

    // ---- map source halfedges to output halfedges and verify topology ----
    std::vector<int> src_he_cut_he(m_src_halfedge_slots, -1);

    auto const out_h_count = ll.size_valid_halfedges();
    std::vector<int> cut_he_src(out_h_count, -1);
    std::vector<int> cut_he_to(out_h_count, -1);

    // output halfedges of each output face in face order
    std::vector<int> face_he0(n_faces);
    for (auto fi = 0; fi < n_faces; ++fi)
        face_he0[fi] = ll.halfedge_of(out_face[fi]).value;

    // every output halfedge records its target cut vertex
    for (auto h = 0; h < out_h_count; ++h)
        cut_he_to[h] = ll.to_vertex_of(halfedge_index(h)).value;

    for (auto fi = 0; fi < n_faces; ++fi)
    {
        auto const sf = m_valid_faces[fi];
        // source halfedge per source to-vertex within this source face
        int src_by_vertex[3];
        auto sh = m_snap_face_he[sf].value;
        for (auto k = 0; k < 3; ++k)
        {
            src_by_vertex[k] = sh;
            sh = m_snap_next[sh].value;
        }
        auto find_src = [&](int src_v) {
            for (auto k = 0; k < 3; ++k)
                if (src_to_vertex(src_by_vertex[k]) == src_v)
                    return src_by_vertex[k];
            return -1;
        };

        auto h = face_he0[fi];
        for (auto k = 0; k < 3; ++k)
        {
            cut_he_src[h] = find_src(cut_vertex_src[cut_he_to[h]]);
            if (cut_he_src[h] < 0)
                throw std::invalid_argument("uv_unwrap: cut vertex mapping mismatch");
            src_he_cut_he[cut_he_src[h]] = h;
            h = ll.next_halfedge_of(halfedge_index(h)).value;
        }
    }

    // ---- chart decomposition over output faces ----
    std::vector<int> face_chart(n_faces, -1);
    std::vector<std::vector<int>> chart_faces;
    for (auto fi = 0; fi < n_faces; ++fi)
    {
        if (face_chart[fi] >= 0)
            continue;
        auto c = (int)chart_faces.size();
        chart_faces.push_back({});
        std::queue<int> q;
        q.push(fi);
        face_chart[fi] = c;
        while (!q.empty())
        {
            auto cur = q.front();
            q.pop();
            chart_faces[c].push_back(cur);
            auto h = face_he0[cur];
            for (auto k = 0; k < 3; ++k)
            {
                auto oh = h ^ 1;
                if (!ll.is_boundary(halfedge_index(oh)))
                {
                    auto nf = ll.face_of(halfedge_index(oh)).value;
                    if (face_chart[nf] < 0)
                    {
                        face_chart[nf] = c;
                        q.push(nf);
                    }
                }
                h = ll.next_halfedge_of(halfedge_index(h)).value;
            }
        }
    }

    // every chart must be a single-boundary disk
    std::vector<int> vertex_chart(cut_vertex_src.size(), -1);
    std::vector<std::vector<int>> chart_vertices(chart_faces.size());
    for (std::size_t c = 0; c < chart_faces.size(); ++c)
    {
        std::vector<char> seen_he(out_h_count, 0);
        int boundary_loops = 0;
        for (auto fi : chart_faces[c])
        {
            auto h = face_he0[fi];
            for (auto k = 0; k < 3; ++k)
            {
                auto oh = h ^ 1;
                if (ll.is_boundary(halfedge_index(oh)) && !seen_he[oh])
                {
                    auto bh = oh;
                    do
                    {
                        if (seen_he[bh])
                            throw std::invalid_argument("uv_unwrap: seam set does not open the mesh into disks");
                        seen_he[bh] = 1;
                        bh = ll.next_halfedge_of(halfedge_index(bh)).value;
                    } while (bh != oh);
                    ++boundary_loops;
                }
                h = ll.next_halfedge_of(halfedge_index(h)).value;
            }
        }
        if (boundary_loops != 1)
            throw std::invalid_argument("uv_unwrap: seam set does not open the mesh into disks");

        for (auto fi : chart_faces[c])
            for (auto k = 0; k < 3; ++k)
            {
                auto cv = out_face_corners[fi][k];
                if (vertex_chart[cv] < 0)
                {
                    vertex_chart[cv] = (int)c;
                    chart_vertices[c].push_back(cv);
                }
            }
    }
    for (auto cv : isolated_cut)
        vertex_chart[cv] = -1;

    // ---- commit ----
    m_cut_mesh = std::move(mesh);
    m_cut_face_src = std::move(out_face_src);
    m_cut_vertex_src = std::move(cut_vertex_src);
    m_src_he_cut_he = std::move(src_he_cut_he);
    m_cut_he_src = std::move(cut_he_src);
    m_cut_he_to = std::move(cut_he_to);
    m_cut_face_corners = std::move(out_face_corners);
    m_cut_vertex_chart = std::move(vertex_chart);
    m_chart_faces = std::move(chart_faces);
    m_chart_vertices = std::move(chart_vertices);
    m_chart_count = m_chart_faces.size();
}

// ===========================================================================
// solve
// ===========================================================================
std::shared_ptr<unwrap_result const> uv_unwrap_session::solve(std::vector<unwrap_pin> const& pins)
{
    if (!m_has_seams)
        throw std::invalid_argument("uv_unwrap: set_seams must be called before solve");

    // ---- validate pins ----
    std::map<int, std::array<double, 2>> pin_by_cut_vertex;
    for (auto const& pin : pins)
    {
        auto sh = pin.source_halfedge;
        if (sh < 0 || sh >= m_src_halfedge_slots || m_halfedge_removed[sh])
            throw std::invalid_argument("uv_unwrap: pin references an invalid source halfedge");
        if (src_boundary_he(sh))
            throw std::invalid_argument("uv_unwrap: boundary halfedges cannot be pinned");
        if (!std::isfinite(pin.uv[0]) || !std::isfinite(pin.uv[1]))
            throw std::invalid_argument("uv_unwrap: pin target must be finite");

        auto ch = m_src_he_cut_he[sh];
        if (ch < 0)
            throw std::invalid_argument("uv_unwrap: pin halfedge has no cut counterpart");
        auto cv = m_cut_he_to[ch];
        if (m_cut_vertex_chart[cv] < 0)
            throw std::invalid_argument("uv_unwrap: pin does not belong to a face chart");
        if (pin_by_cut_vertex.count(cv))
            throw std::invalid_argument("uv_unwrap: output vertex is constrained more than once");
        pin_by_cut_vertex[cv] = pin.uv;
    }

    // per-chart pin bookkeeping
    std::vector<std::set<int>> chart_pins(m_chart_count);
    std::vector<std::map<int, std::array<double, 2>>> chart_pin_uv(m_chart_count);
    for (auto const& kv : pin_by_cut_vertex)
    {
        auto cv = kv.first;
        auto c = m_cut_vertex_chart[cv];
        chart_pins[c].insert(cv);
        chart_pin_uv[c][cv] = kv.second;
    }
    for (std::size_t c = 0; c < m_chart_count; ++c)
    {
        if (chart_pins[c].size() < 2)
            throw std::invalid_argument("uv_unwrap: each chart needs at least two pinned output vertices");
        auto const& uvs = chart_pin_uv[c];
        for (auto a = uvs.begin(); a != uvs.end(); ++a)
            for (auto b = std::next(a); b != uvs.end(); ++b)
                if (a->second == b->second)
                    throw std::invalid_argument("uv_unwrap: pin targets within a chart must not coincide");
    }

    // ---- build or reuse reduced systems, then solve ----
    m_cache.resize(m_chart_count);
    std::vector<std::vector<std::array<double, 2>>> chart_uv(m_chart_count);
    std::vector<chart_system*> systems(m_chart_count, nullptr);
    std::vector<std::unique_ptr<chart_system>> staged; // kept until the whole solve succeeds

    for (std::size_t c = 0; c < m_chart_count; ++c)
    {
        auto const& key = chart_pins[c];
        auto it = m_cache[c].find(key);
        if (it != m_cache[c].end())
        {
            auto* sys = it->second.get();
            sys->pin_uv = chart_pin_uv[c]; // targets changed, structure reused
            systems[c] = sys;
            continue;
        }

        auto owned = std::unique_ptr<chart_system>(
            new chart_system(chart_system::build(*this, (int)c, key, chart_pin_uv[c])));
        if (owned->n_free > 0)
            owned->ensure_factor(); // throws runtime_error on singularity;
                                    // nothing is cached or counted yet
        systems[c] = owned.get();
        staged.push_back(std::move(owned));
    }

    // solve every chart first; a numerical failure must publish neither a
    // result nor a new system or build count
    double total_energy = 0.0;
    for (std::size_t c = 0; c < m_chart_count; ++c)
    {
        auto* sys = systems[c];
        chart_uv[c].assign(m_cut_vertex_src.size(), {{0.0, 0.0}});
        sys->solve(chart_uv[c]);
        for (auto const& uv : chart_uv[c])
            if (!std::isfinite(uv[0]) || !std::isfinite(uv[1]))
                throw std::runtime_error("uv_unwrap: non-finite solution");
        total_energy += sys->energy(chart_uv[c]);
    }
    if (!std::isfinite(total_energy))
        throw std::runtime_error("uv_unwrap: non-finite energy");

    // all charts solved: publish the new systems and the build count
    for (std::size_t c = 0; c < m_chart_count; ++c)
    {
        auto const& key = chart_pins[c];
        if (m_cache[c].count(key))
            continue;
        auto* sys = systems[c];
        if (sys->n_free > 0)
            ++m_build_count;
        // transfer ownership out of the staging vector
        for (auto& up : staged)
            if (up.get() == sys)
            {
                m_cache[c].emplace(key, std::move(up));
                break;
            }
    }
    staged.clear();

    // ---- publish the result ----
    auto result = std::make_shared<unwrap_result>();
    result->mesh.reset(new Mesh());
    result->mesh->copy_from(*m_cut_mesh);
    auto& out = *result->mesh;
    auto const oll = low_level_api(out);

    // the cut mesh is compact; slot order is preserved by copy_from()
    int const out_v = oll.size_valid_vertices();
    int const out_f = oll.size_valid_faces();
    int const out_h = oll.size_valid_halfedges();

    result->positions.resize(out_v);
    result->vertex_source.resize(out_v);
    for (auto v = 0; v < out_v; ++v)
    {
        result->vertex_source[v] = m_cut_vertex_src[v];
        result->positions[v] = m_snap_positions[m_cut_vertex_src[v]];
    }

    result->uv.assign(out_h, {{0.0, 0.0, 0.0}});
    result->normals.assign(out_h, {{0.0, 0.0, 0.0}});
    result->halfedge_source.assign(out_h, -1);
    result->face_source.resize(out_f);
    for (auto fi = 0; fi < out_f; ++fi)
        result->face_source[fi] = m_cut_face_src[fi];

    for (auto h = 0; h < out_h; ++h)
    {
        auto src_he = m_cut_he_src[h];
        if (src_he < 0)
            continue; // boundary: zero uv / normal, source -1
        result->halfedge_source[h] = src_he;
        result->normals[h] = m_snap_normals[src_he];
        auto cv = m_cut_he_to[h];
        auto c = m_cut_vertex_chart[cv];
        if (c >= 0)
        {
            result->uv[h] = {{chart_uv[c][cv][0], chart_uv[c][cv][1], 0.0}};
        }
    }

    result->chart_count = m_chart_count;
    result->energy = total_energy;
    return result;
}
} // namespace polymesh
