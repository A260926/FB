//
//   Contract tests for OpenSubdiv::Bfr::ClipRegularSurfaceMesh.
//
//   Registers exactly three groups ("bounds", "topology", "attributes")
//   through task_cases/task_case_count as required by task_support/driver.c.
//   This file intentionally defines no main().
//

#include "task_support/check.h"
#include "task_support/grid.h"

#include <opensubdiv/far/topologyDescriptor.h>
#include <opensubdiv/far/topologyRefinerFactory.h>
#include <opensubdiv/far/topologyRefiner.h>
#include <opensubdiv/far/topologyLevel.h>
#include <opensubdiv/bfr/clipSurface.h>
#include <opensubdiv/bfr/refinerSurfaceFactory.h>
#include <opensubdiv/bfr/surface.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

using OpenSubdiv::Far::TopologyDescriptor;
using OpenSubdiv::Far::TopologyRefiner;
using OpenSubdiv::Far::TopologyRefinerFactory;
using OpenSubdiv::Sdc::SCHEME_CATMARK;
using OpenSubdiv::Sdc::Options;
using ClipMesh = OpenSubdiv::Bfr::ClippedMesh;
using ClipPlane = OpenSubdiv::Bfr::ClipPlane;
using ClipOptions = OpenSubdiv::Bfr::ClipOptions;
using ClipCorner = OpenSubdiv::Bfr::ClipCorner;

namespace {

constexpr double kPi = 3.14159265358979323846;

double planeScale(ClipPlane const & p) {
    return std::sqrt(p.normal[0] * p.normal[0] + p.normal[1] * p.normal[1] +
                     p.normal[2] * p.normal[2]);
}
void normalizedPlane(ClipPlane const & p, double n[3], double & d) {
    double l = planeScale(p);
    n[0] = p.normal[0] / l; n[1] = p.normal[1] / l; n[2] = p.normal[2] / l;
    d = p.offset / l;
}
double planeG(ClipPlane const & p, std::array<double, 3> const & q) {
    double n[3], d; normalizedPlane(p, n, d);
    return n[0] * q[0] + n[1] * q[1] + n[2] * q[2] + d;
}

// ---------------------------------------------------------------------------
// Grid test mesh builder (regular quad cage, optional seam / shared UVs)
// ---------------------------------------------------------------------------

struct TestMesh {
    int W = 0, H = 0;
    std::vector<double> pos;
    std::vector<double> uv;
    std::vector<int> sizes;
    std::vector<int> indices;
    std::vector<int> uvIndices;
    std::vector<int> creasePairs;
    std::vector<float> creaseWeights;
    std::vector<int> holes;
    TopologyDescriptor desc;
    TopologyDescriptor::FVarChannel fch;
    std::unique_ptr<TopologyRefiner> ref;

    int fxCount() const { return W - 1; }
    int fyCount() const { return H - 1; }
    int faceId(int x, int y) const { return y * (W - 1) + x; }
    int vertexId(int x, int y) const { return y * W + x; }
};

enum UvMode { UV_SEAM_ISLANDS = 0, UV_SHARED_VERTEX = 1, UV_NONE = 2 };

TestMesh makeGrid(int W, int H, std::function<double(int, int)> zfn, UvMode uvMode) {
    TestMesh g;
    g.W = W; g.H = H;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            double z = zfn ? zfn(x, y) : 0.0;
            g.pos.push_back(static_cast<double>(x));
            g.pos.push_back(static_cast<double>(y));
            g.pos.push_back(z);
        }
    int nF = (W - 1) * (H - 1);
    for (int y = 0; y < H - 1; ++y) {
        for (int x = 0; x < W - 1; ++x) {
            g.sizes.push_back(4);
            g.indices.push_back(g.vertexId(x, y));
            g.indices.push_back(g.vertexId(x + 1, y));
            g.indices.push_back(g.vertexId(x + 1, y + 1));
            g.indices.push_back(g.vertexId(x, y + 1));
            if (uvMode == UV_SEAM_ISLANDS) {
                for (int k = 0; k < 4; ++k) {
                    int ux = (k == 1 || k == 2) ? 1 : 0;
                    int uy = (k >= 2) ? 1 : 0;
                    g.uvIndices.push_back(static_cast<int>(g.uvIndices.size()));
                    g.uv.push_back(x * 10.0 + ux);
                    g.uv.push_back(y * 10.0 + uy);
                }
            } else if (uvMode == UV_SHARED_VERTEX) {
                for (int k = 0; k < 4; ++k) {
                    int cx = (k == 1 || k == 2) ? x + 1 : x;
                    int cy = (k >= 2) ? y + 1 : y;
                    g.uvIndices.push_back(g.vertexId(cx, cy));
                }
            }
        }
    }
    if (uvMode == UV_SHARED_VERTEX) {
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                g.uv.push_back(x * 0.5);
                g.uv.push_back(y * 0.5);
            }
        g.fch.numValues = W * H;
    } else if (uvMode == UV_SEAM_ISLANDS) {
        g.fch.numValues = 4 * nF;
    } else {
        g.fch.numValues = 0;
    }
    g.fch.valueIndices = g.uvIndices.empty() ? nullptr : g.uvIndices.data();

    g.desc.numVertices = W * H;
    g.desc.numFaces = nF;
    g.desc.numVertsPerFace = g.sizes.data();
    g.desc.vertIndicesPerFace = g.indices.data();
    if (uvMode != UV_NONE) {
        g.desc.numFVarChannels = 1;
        g.desc.fvarChannels = &g.fch;
    }
    if (!g.creasePairs.empty()) {
        g.desc.numCreases = static_cast<int>(g.creasePairs.size() / 2);
        g.desc.creaseVertexIndexPairs = g.creasePairs.data();
        g.desc.creaseWeights = g.creaseWeights.data();
    }
    if (!g.holes.empty()) {
        g.desc.numHoles = static_cast<int>(g.holes.size());
        g.desc.holeIndices = g.holes.data();
    }
    TopologyRefinerFactory<TopologyDescriptor>::Options o(SCHEME_CATMARK);
    o.schemeOptions.SetVtxBoundaryInterpolation(Options::VTX_BOUNDARY_EDGE_ONLY);
    g.ref.reset(TopologyRefinerFactory<TopologyDescriptor>::Create(g.desc, o));
    return g;
}

bool callClip(TestMesh & g, std::vector<int> const & sel, ClipPlane const & pl,
              ClipOptions const & opt, ClipMesh & m, std::string & err) {
    return OpenSubdiv::Bfr::ClipRegularSurfaceMesh(
        *g.ref, g.pos, g.uv, sel, pl, opt, m, err);
}

ClipOptions defaultOpt(double tol = 1e-3, double ptol = 1e-8, int depth = 18) {
    return ClipOptions{ tol, ptol, depth };
}

// ---------------------------------------------------------------------------
// Independent reference: tensor cubic B-spline of the regular grid 4x4 block
// (written independently of the Bfr evaluation path).
// ---------------------------------------------------------------------------

void refBSpline3(std::vector<double> const & pos, int W, int fx, int fy,
                 double u, double v, double P[3], double Du[3], double Dv[3]) {
    auto curve = [](double t, double w[4], double dw[4]) {
        double t2 = t * t, t3 = t2 * t, s = 1.0 / 6.0;
        w[0] = s * (1.0 - 3.0 * (t - t2) - t3);
        w[1] = s * (4.0 - 6.0 * t2 + 3.0 * t3);
        w[2] = s * (1.0 + 3.0 * (t + t2 - t3));
        w[3] = s * t3;
        if (dw) {
            dw[0] = -0.5 * t2 + t - 0.5;
            dw[1] = 1.5 * t2 - 2.0 * t;
            dw[2] = -1.5 * t2 + t + 0.5;
            dw[3] = 0.5 * t2;
        }
    };
    double wu[4], wv[4], du[4], dv[4];
    curve(u, wu, du); curve(v, wv, dv);
    for (int k = 0; k < 3; ++k) P[k] = Du[k] = Dv[k] = 0.0;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            int gx = fx - 1 + j, gy = fy - 1 + i;
            int vi = gy * W + gx;
            double c[3] = { pos[vi * 3], pos[vi * 3 + 1], pos[vi * 3 + 2] };
            double w = wu[j] * wv[i];
            for (int k = 0; k < 3; ++k) {
                P[k] += w * c[k];
                Du[k] += du[j] * wv[i] * c[k];
                Dv[k] += wu[j] * dv[i] * c[k];
            }
        }
}

void refBSpline2(std::vector<double> const & uvCtrl, int W, int fx, int fy,
                 double u, double v, double T[2]) {
    auto curve = [](double t, double w[4]) {
        double t2 = t * t, t3 = t2 * t, s = 1.0 / 6.0;
        w[0] = s * (1.0 - 3.0 * (t - t2) - t3);
        w[1] = s * (4.0 - 6.0 * t2 + 3.0 * t3);
        w[2] = s * (1.0 + 3.0 * (t + t2 - t3));
        w[3] = s * t3;
    };
    double wu[4], wv[4]; curve(u, wu); curve(v, wv);
    T[0] = T[1] = 0.0;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            int vi = (fy - 1 + i) * W + (fx - 1 + j);
            double w = wu[j] * wv[i];
            T[0] += w * uvCtrl[vi * 2];
            T[1] += w * uvCtrl[vi * 2 + 1];
        }
}

double triSampleMaxError(TestMesh const & g, ClipMesh const & m, int samples) {
    double worst = 0.0;
    int nS = samples;
    for (size_t ti = 0; ti < m.triangles.size(); ++ti) {
        auto const & t = m.triangles[ti];
        int f = m.sourceFaces[ti];
        int fx = f % g.fxCount(), fy = f / g.fxCount();
        for (int a = 0; a <= nS; ++a)
            for (int b = 0; b <= nS - a; ++b) {
                double l0 = (nS - a - b) / static_cast<double>(nS);
                double l1 = a / static_cast<double>(nS);
                double l2 = b / static_cast<double>(nS);
                double u = l0 * m.corners[ti * 3 + 0].parameter[0] +
                           l1 * m.corners[ti * 3 + 1].parameter[0] +
                           l2 * m.corners[ti * 3 + 2].parameter[0];
                double v = l0 * m.corners[ti * 3 + 0].parameter[1] +
                           l1 * m.corners[ti * 3 + 1].parameter[1] +
                           l2 * m.corners[ti * 3 + 2].parameter[1];
                double P[3], Du[3], Dv[3];
                refBSpline3(g.pos, g.W, fx, fy, u, v, P, Du, Dv);
                double L[3] = { 0, 0, 0 };
                double lam[3] = { l0, l1, l2 };
                for (int k = 0; k < 3; ++k)
                    for (int c = 0; c < 3; ++c) {
                        auto const & q = m.positions[t[c]];
                        L[k] += lam[c] * q[k];
                    }
                double e = std::sqrt((P[0] - L[0]) * (P[0] - L[0]) +
                                     (P[1] - L[1]) * (P[1] - L[1]) +
                                     (P[2] - L[2]) * (P[2] - L[2]));
                worst = std::max(worst, e);
            }
    }
    return worst;
}

double maxPositionRefError(TestMesh const & g, ClipMesh const & m) {
    double worst = 0.0;
    for (size_t ti = 0; ti < m.triangles.size(); ++ti) {
        int f = m.sourceFaces[ti];
        int fx = f % g.fxCount(), fy = f / g.fxCount();
        for (int k = 0; k < 3; ++k) {
            auto const & cc = m.corners[ti * 3 + k];
            double P[3], Du[3], Dv[3];
            refBSpline3(g.pos, g.W, fx, fy, cc.parameter[0], cc.parameter[1], P, Du, Dv);
            auto const & q = m.positions[m.triangles[ti][k]];
            double e = std::sqrt((P[0] - q[0]) * (P[0] - q[0]) +
                                 (P[1] - q[1]) * (P[1] - q[1]) +
                                 (P[2] - q[2]) * (P[2] - q[2]));
            worst = std::max(worst, e);
        }
    }
    return worst;
}

double meshArea3D(ClipMesh const & m) {
    double a = 0.0;
    for (auto const & t : m.triangles) {
        auto const & p = m.positions[t[0]];
        auto const & q = m.positions[t[1]];
        auto const & r = m.positions[t[2]];
        double ux = q[0] - p[0], uy = q[1] - p[1], uz = q[2] - p[2];
        double vx = r[0] - p[0], vy = r[1] - p[1], vz = r[2] - p[2];
        double cx = uy * vz - uz * vy, cy = uz * vx - ux * vz, cz = ux * vy - uy * vx;
        a += 0.5 * std::sqrt(cx * cx + cy * cy + cz * cz);
    }
    return a;
}

// Undirected position-pair edge incidence.
std::map<std::pair<unsigned, unsigned>, int> edgeIncidence(ClipMesh const & m) {
    std::map<std::pair<unsigned, unsigned>, int> cnt;
    for (auto const & t : m.triangles)
        for (int k = 0; k < 3; ++k) {
            unsigned a = t[k], b = t[(k + 1) % 3];
            if (a > b) std::swap(a, b);
            ++cnt[{ a, b }];
        }
    return cnt;
}

// Clip-boundary edges: mesh boundary edges whose two endpoints lie on plane.
struct ClipGraph {
    std::set<unsigned> vertices;
    std::map<unsigned, std::set<unsigned>> adj;
    int clipEdgeCount = 0;
    double maxPlaneDistance = 0.0;
};

ClipGraph extractClipGraph(ClipPlane const & pl, ClipMesh const & m, double gEps) {
    ClipGraph cg;
    auto ec = edgeIncidence(m);
    for (auto const & kv : ec) {
        if (kv.second != 1) continue;
        auto const & pa = m.positions[kv.first.first];
        auto const & pb = m.positions[kv.first.second];
        double ga = planeG(pl, pa), gb = planeG(pl, pb);
        if (std::fabs(ga) <= gEps && std::fabs(gb) <= gEps) {
            cg.clipEdgeCount++;
            cg.maxPlaneDistance = std::max(cg.maxPlaneDistance, std::max(std::fabs(ga), std::fabs(gb)));
            unsigned a = kv.first.first, b = kv.first.second;
            cg.vertices.insert(a); cg.vertices.insert(b);
            cg.adj[a].insert(b); cg.adj[b].insert(a);
        }
    }
    return cg;
}

// ---------------------------------------------------------------------------
// Cross-face coarse-edge sequence coordination check.
// For every global coarse edge, collect per-face canonical parameter knots
// and the shared position indices; adjacent selected faces must produce the
// same ordered sub-segments with identical position indices.
// ---------------------------------------------------------------------------

static void localEdgeT(int edgeI, double u, double v, double & t) {
    switch (edgeI) {
    case 0: t = u; break;
    case 1: t = v; break;
    case 2: t = 1.0 - u; break;
    default: t = 1.0 - v; break;
    }
}

bool checkEdgeCoordination(TopologyRefiner const & ref, ClipMesh const & m,
                          std::string & report) {
    auto const & lvl = ref.GetLevel(0);
    int nE = lvl.GetNumEdges();
    std::vector<int> ea(nE), eb(nE);
    std::map<std::pair<int, int>, int> pairEdge;
    for (int e = 0; e < nE; ++e) {
        OpenSubdiv::Far::ConstIndexArray ev = lvl.GetEdgeVertices(e);
        ea[e] = std::min(ev[0], ev[1]);
        eb[e] = std::max(ev[0], ev[1]);
        pairEdge[{ ea[e], eb[e] }] = e;
    }

    // e -> face -> sorted unique (canonical s, position index)
    std::map<int, std::map<int, std::vector<std::pair<double, unsigned>>>> seqs;
    for (size_t ti = 0; ti < m.triangles.size(); ++ti) {
        int f = m.sourceFaces[ti];
        OpenSubdiv::Far::ConstIndexArray fv = lvl.GetFaceVertices(f);
        for (int k = 0; k < 3; ++k) {
            ClipCorner const & cc = m.corners[ti * 3 + k];
            double u = cc.parameter[0], v = cc.parameter[1];
            unsigned pos = m.triangles[ti][k];
            int edges[2]; double ts[2]; int ne = 0;
            if (v == 0.0) { edges[ne] = 0; localEdgeT(0, u, v, ts[ne]); ++ne; }
            if (u == 1.0) { edges[ne] = 1; localEdgeT(1, u, v, ts[ne]); ++ne; }
            if (v == 1.0) { edges[ne] = 2; localEdgeT(2, u, v, ts[ne]); ++ne; }
            if (u == 0.0) { edges[ne] = 3; localEdgeT(3, u, v, ts[ne]); ++ne; }
            for (int q = 0; q < ne; ++q) {
                int i = edges[q];
                int va = fv[i], vb = fv[(i + 1) % 4];
                auto it = pairEdge.find({ std::min(va, vb), std::max(va, vb) });
                if (it == pairEdge.end()) { report = "cannot map face edge"; return false; }
                int e = it->second;
                int dir = (va == ea[e] && vb == eb[e]) ? 1 : -1;
                double s = (dir > 0) ? ts[q] : 1.0 - ts[q];
                seqs[e][f].push_back({ s, pos });
            }
        }
    }

    for (auto & ekv : seqs) {
        int e = ekv.first;
        auto & perFace = ekv.second;
        if (perFace.size() < 2) continue; // only one selected incident face
        // Normalize each face list: sort by s and drop duplicates.
        std::map<int, std::vector<std::pair<double, unsigned>>> norm;
        for (auto & fkv : perFace) {
            auto & vec = fkv.second;
            std::sort(vec.begin(), vec.end(),
                      [](auto const & a, auto const & b) { return a.first < b.first; });
            std::vector<std::pair<double, unsigned>> uniq;
            for (auto const & rec : vec) {
                if (!uniq.empty() && std::fabs(rec.first - uniq.back().first) < 1e-10) {
                    if (rec.second != uniq.back().second) {
                        report = "same edge parameter maps to different positions";
                        return false;
                    }
                    continue;
                }
                uniq.push_back(rec);
            }
            norm[fkv.first] = std::move(uniq);
        }
        auto it0 = norm.begin();
        auto const & ref = it0->second;
        for (auto it = ++norm.begin(); it != norm.end(); ++it) {
            auto const & cur = it->second;
            if (cur.size() != ref.size()) {
                char buf[256];
                std::snprintf(buf, sizeof(buf),
                              "edge %d face %d has %zu knots vs reference face %d %zu",
                              e, it->first, cur.size(), it0->first, ref.size());
                report = buf;
                return false;
            }
            for (size_t i = 0; i < ref.size(); ++i) {
                if (std::fabs(cur[i].first - ref[i].first) > 1e-9) {
                    char buf[256];
                    std::snprintf(buf, sizeof(buf), "edge %d knot sequence mismatch at %zu", e, i);
                    report = buf;
                    return false;
                }
                if (cur[i].second != ref[i].second) {
                    char buf[256];
                    std::snprintf(buf, sizeof(buf),
                                  "edge %d shared knot has different position indices", e);
                    report = buf;
                    return false;
                }
            }
        }
    }
    return true;
}

bool meshLayoutValid(ClipMesh const & m, std::string & report) {
    if (m.corners.size() != 3 * m.triangles.size()) { report = "corner count"; return false; }
    if (m.sourceFaces.size() != m.triangles.size()) { report = "source face count"; return false; }
    std::set<unsigned> referenced;
    for (auto const & t : m.triangles) {
        std::set<unsigned> three;
        for (unsigned id : t) {
            if (id >= m.positions.size()) { report = "bad position index"; return false; }
            referenced.insert(id); three.insert(id);
        }
        if (three.size() != 3) { report = "degenerate triangle indices"; return false; }
        auto const & p = m.positions[t[0]];
        auto const & q = m.positions[t[1]];
        auto const & r = m.positions[t[2]];
        double area2 = (q[0] - p[0]) * (r[1] - p[1]) - (q[1] - p[1]) * (r[0] - p[0]);
        double area3 = std::sqrt(
            std::pow((q[1] - p[1]) * (r[2] - p[2]) - (q[2] - p[2]) * (r[1] - p[1]), 2) +
            std::pow((q[2] - p[2]) * (r[0] - p[0]) - (q[0] - p[0]) * (r[2] - p[2]), 2) +
            std::pow((q[0] - p[0]) * (r[1] - p[1]) - (q[1] - p[1]) * (r[0] - p[0]), 2));
        if (!(area2 > 0.0) || !(area3 > 1e-18)) { report = "bad winding/area"; return false; }
    }
    for (unsigned i = 0; i < m.positions.size(); ++i)
        if (referenced.find(i) == referenced.end()) { report = "unreferenced position"; return false; }
    for (auto const & c : m.corners) {
        if (c.parameter[0] < -1e-12 || c.parameter[0] > 1.0 + 1e-12 ||
            c.parameter[1] < -1e-12 || c.parameter[1] > 1.0 + 1e-12) {
            report = "parameter out of [0,1]"; return false;
        }
        double nl = std::sqrt(c.normal[0] * c.normal[0] + c.normal[1] * c.normal[1] +
                              c.normal[2] * c.normal[2]);
        if (std::fabs(nl - 1.0) > 1e-10) { report = "normal not unit"; return false; }
        if (!std::isfinite(c.uv[0]) || !std::isfinite(c.uv[1])) { report = "non-finite uv"; return false; }
    }
    return true;
}

bool meshesEqual(ClipMesh const & a, ClipMesh const & b) {
    if (a.positions.size() != b.positions.size() ||
        a.triangles.size() != b.triangles.size() ||
        a.sourceFaces.size() != b.sourceFaces.size() ||
        a.corners.size() != b.corners.size()) return false;
    for (size_t i = 0; i < a.positions.size(); ++i)
        for (int k = 0; k < 3; ++k) if (a.positions[i][k] != b.positions[i][k]) return false;
    for (size_t i = 0; i < a.triangles.size(); ++i)
        for (int k = 0; k < 3; ++k) if (a.triangles[i][k] != b.triangles[i][k]) return false;
    for (size_t i = 0; i < a.sourceFaces.size(); ++i)
        if (a.sourceFaces[i] != b.sourceFaces[i]) return false;
    for (size_t i = 0; i < a.corners.size(); ++i)
        for (int k = 0; k < 2; ++k) {
            if (a.corners[i].parameter[k] != b.corners[i].parameter[k]) return false;
            if (a.corners[i].uv[k] != b.corners[i].uv[k]) return false;
        }
    for (size_t i = 0; i < a.corners.size(); ++i)
        for (int k = 0; k < 3; ++k)
            if (a.corners[i].normal[k] != b.corners[i].normal[k]) return false;
    return true;
}

// Curved height fields used by several cases.
double curvedA(int x, int y) {
    return 0.35 * std::sin(0.8 * x) * std::cos(0.8 * y) +
           0.05 * ((x - 3) * (x - 3) + (y - 3) * (y - 3)) / 9.0;
}
double bumpB(int x, int y) {
    double dx = x - 4, dy = y - 4;
    return 1.5 * std::exp(-(dx * dx + dy * dy) / 3.0);
}

std::vector<int> blockSelection(TestMesh const & g, int x0, int y0, int nx, int ny) {
    std::vector<int> sel;
    for (int y = y0; y < y0 + ny; ++y)
        for (int x = x0; x < x0 + nx; ++x)
            sel.push_back(g.faceId(x, y));
    return sel;
}

} // namespace

// ===========================================================================
// bounds group
// ===========================================================================

static int bounds_flat_consumer_grid(void) {
    Grid g; // task_support/grid.h: 5x5 flat seam-UV cage, fixed consumer selection
    ClipMesh m; std::string err;
    ClipPlane pl{ { 0.0, 0.0, 1.0 }, 1.0 }; // z + 1 >= 0 keeps the z=0 patch
    ClipOptions opt{ 1e-3, 1e-8, 16 };
    bool ok = OpenSubdiv::Bfr::ClipRegularSurfaceMesh(
        *g.topology, g.positions, g.uv, { 5, 6, 9, 10 }, pl, opt, m, err);
    TASK_CHECK(ok);
    TASK_CHECK(err.empty());
    TASK_CHECK(!m.positions.empty() && !m.triangles.empty());
    TASK_CHECK(m.corners.size() == 3 * m.triangles.size());
    TASK_CHECK(m.sourceFaces.size() == m.triangles.size());
    std::string report;
    TASK_CHECK(meshLayoutValid(m, report));
    double area = 0.0;
    for (auto const & t : m.triangles) {
        auto const & a = m.positions[t[0]];
        auto const & b = m.positions[t[1]];
        auto const & c = m.positions[t[2]];
        area += 0.5 * ((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]));
    }
    TASK_CHECK(std::fabs(area - 4.0) < 1e-8);
    TASK_CHECK(m.positions.size() == 9); // shared 3x3 block corners
    TASK_CHECK(m.triangles.size() == 8);  // two triangles per quad
    return 0;
}

static int bounds_curved_cross_face(void) {
    TestMesh g = makeGrid(7, 7, curvedA, UV_SEAM_ISLANDS);
    TASK_CHECK(g.ref != nullptr);
    std::vector<int> sel = blockSelection(g, 1, 1, 4, 4);
    ClipPlane pl{ { 0.25, -0.15, 1.0 }, -0.15 };
    ClipOptions opt = defaultOpt(1e-3, 1e-8, 18);
    ClipMesh m; std::string err;
    TASK_CHECK(callClip(g, sel, pl, opt, m, err));
    TASK_CHECK(!m.triangles.empty());
    std::string report;
    TASK_CHECK(meshLayoutValid(m, report));
    TASK_CHECK(maxPositionRefError(g, m) < 1e-9);
    double sampled = triSampleMaxError(g, m, 8);
    TASK_CHECK(sampled <= 1.5e-3);
    auto ec = edgeIncidence(m);
    for (auto const & kv : ec) TASK_CHECK(kv.second <= 2);
    ClipGraph cg = extractClipGraph(pl, m, 1e-6);
    TASK_CHECK(cg.clipEdgeCount > 20);
    TASK_CHECK(cg.maxPlaneDistance <= 1e-8 + 1e-9);
    // The clip must cross coarse edges: clip vertices shared between faces
    // are position indices referenced by corners of two source faces.
    std::map<unsigned, std::set<int>> posFaces;
    for (size_t ti = 0; ti < m.triangles.size(); ++ti)
        for (int k = 0; k < 3; ++k)
            posFaces[m.triangles[ti][k]].insert(m.sourceFaces[ti]);
    int sharedClip = 0;
    for (unsigned v : cg.vertices)
        if (posFaces[v].size() >= 2) ++sharedClip;
    TASK_CHECK(sharedClip > 0);
    return 0;
}

static int bounds_internal_loop_same_side_corners(void) {
    TestMesh g = makeGrid(9, 9, bumpB, UV_SEAM_ISLANDS);
    TASK_CHECK(g.ref != nullptr);
    // Central 4x4 block; all four outer block corners sit below z=0.5 while
    // the bump (center z=1.5) produces a closed z=0.5 contour inside.
    std::vector<int> sel = blockSelection(g, 2, 2, 4, 4);
    ClipPlane pl{ { 0.0, 0.0, 1.0 }, -0.5 };
    ClipOptions opt = defaultOpt(1e-3, 1e-8, 20);
    ClipMesh m; std::string err;
    TASK_CHECK(callClip(g, sel, pl, opt, m, err));
    TASK_CHECK(!m.triangles.empty());
    std::string report;
    TASK_CHECK(meshLayoutValid(m, report));
    TASK_CHECK(maxPositionRefError(g, m) < 1e-9);
    double sampled = triSampleMaxError(g, m, 8);
    TASK_CHECK(sampled <= 1.5e-3);

    ClipGraph cg = extractClipGraph(pl, m, 1e-6);
    TASK_CHECK(cg.clipEdgeCount > 100);
    TASK_CHECK(cg.maxPlaneDistance <= 1e-8 + 1e-9);
    // The loop is closed: every clip vertex has clip-graph degree exactly 2.
    for (unsigned v : cg.vertices) {
        auto it = cg.adj.find(v);
        TASK_CHECK(it != cg.adj.end() && it->second.size() == 2);
    }
    // Some clip vertices must lie strictly inside a source face parameter
    // domain (the loop does not merely follow coarse edges).
    int interiorClipCorners = 0;
    for (size_t ti = 0; ti < m.triangles.size(); ++ti)
        for (int k = 0; k < 3; ++k) {
            ClipCorner const & cc = m.corners[ti * 3 + k];
            if (cc.parameter[0] > 1e-4 && cc.parameter[0] < 1 - 1e-4 &&
                cc.parameter[1] > 1e-4 && cc.parameter[1] < 1 - 1e-4) {
                double pg = planeG(pl, m.positions[m.triangles[ti][k]]);
                if (std::fabs(pg) < 1e-6) ++interiorClipCorners;
            }
        }
    TASK_CHECK(interiorClipCorners > 20);

    // Coverage against an independent dense reference clipping area.
    double outArea = meshArea3D(m);
    double refArea = 0.0;
    int N = 140;
    double n[3], d; normalizedPlane(pl, n, d);
    for (int f : sel) {
        int fx = f % g.fxCount(), fy = f / g.fxCount();
        for (int i = 0; i < N; ++i)
            for (int j = 0; j < N; ++j) {
                double u0 = j / static_cast<double>(N), u1 = (j + 1) / static_cast<double>(N);
                double v0 = i / static_cast<double>(N), v1 = (i + 1) / static_cast<double>(N);
                double uv[4][2] = { { u0, v0 }, { u1, v0 }, { u1, v1 }, { u0, v1 } };
                double P[4][3], G[4];
                for (int q = 0; q < 4; ++q) {
                    double Pd[3], Du[3], Dv[3];
                    refBSpline3(g.pos, g.W, fx, fy, uv[q][0], uv[q][1], Pd, Du, Dv);
                    for (int k = 0; k < 3; ++k) P[q][k] = Pd[k];
                    G[q] = n[0] * P[q][0] + n[1] * P[q][1] + n[2] * P[q][2] + d;
                }
                // Add area of each micro-triangle whose centroid is retained.
                for (int tri = 0; tri < 2; ++tri) {
                    int a = tri == 0 ? 0 : 0;
                    int b = tri == 0 ? 1 : 2;
                    int c = tri == 0 ? 2 : 3;
                    double gc = (G[a] + G[b] + G[c]) / 3.0;
                    if (gc < 0.0) continue;
                    double ux = P[b][0] - P[a][0], uy = P[b][1] - P[a][1], uz = P[b][2] - P[a][2];
                    double vx = P[c][0] - P[a][0], vy = P[c][1] - P[a][1], vz = P[c][2] - P[a][2];
                    double cx = uy * vz - uz * vy, cy = uz * vx - ux * vz, cz = ux * vy - uy * vx;
                    refArea += 0.5 * std::sqrt(cx * cx + cy * cy + cz * cz);
                }
            }
    }
    TASK_CHECK(outArea > 0.5 * refArea && outArea < 1.5 * refArea);
    return 0;
}

static int bounds_tolerance_convergence(void) {
    TestMesh g = makeGrid(5, 5, curvedA, UV_SEAM_ISLANDS);
    std::vector<int> sel = { 5, 6, 9, 10 };
    ClipPlane pl{ { 0.3, -0.2, 1.0 }, -0.05 };
    double tols[3] = { 2e-2, 2e-3, 3e-4 };
    size_t prevTris = 0;
    double prevErr = 1e100;
    for (double tol : tols) {
        ClipMesh m; std::string err;
        ClipOptions opt = defaultOpt(tol, 1e-8, 20);
        TASK_CHECK(callClip(g, sel, pl, opt, m, err));
        TASK_CHECK(!m.triangles.empty());
        std::string report;
        TASK_CHECK(meshLayoutValid(m, report));
        double e = triSampleMaxError(g, m, 10);
        TASK_CHECK(e <= tol * 4.0 + 1e-9);
        if (prevTris) {
            TASK_CHECK(m.triangles.size() >= prevTris);
            TASK_CHECK(e <= prevErr * 1.5 + 1e-12);
        }
        prevTris = m.triangles.size();
        prevErr = e;
    }
    return 0;
}

static int bounds_empty_selection(void) {
    Grid g;
    ClipMesh m; std::string err;
    ClipPlane pl{ { 0, 0, 1 }, 0 };
    ClipOptions opt = defaultOpt();
    bool ok = OpenSubdiv::Bfr::ClipRegularSurfaceMesh(
        *g.topology, g.positions, g.uv, {}, pl, opt, m, err);
    TASK_CHECK(ok);
    TASK_CHECK(err.empty());
    TASK_CHECK(m.positions.empty() && m.triangles.empty() &&
               m.sourceFaces.empty() && m.corners.empty());
    return 0;
}

static int bounds_all_rejected_is_empty_success(void) {
    Grid g;
    ClipMesh m; std::string err;
    ClipPlane pl{ { 0, 0, 1 }, -100.0 }; // z - 100 < 0 everywhere on z=0 cage
    ClipOptions opt = defaultOpt();
    bool ok = OpenSubdiv::Bfr::ClipRegularSurfaceMesh(
        *g.topology, g.positions, g.uv, { 5, 6, 9, 10 }, pl, opt, m, err);
    TASK_CHECK(ok);
    TASK_CHECK(err.empty());
    TASK_CHECK(m.triangles.empty());
    return 0;
}

static int bounds_depth_exhaustion_fails(void) {
    TestMesh g = makeGrid(9, 9, bumpB, UV_SEAM_ISLANDS);
    std::vector<int> sel = blockSelection(g, 2, 2, 4, 4);
    ClipPlane pl{ { 0, 0, 1 }, -0.5 };
    ClipMesh m; std::string err;
    ClipOptions opt{ 1e-3, 1e-8, 1 }; // far too shallow for the loop
    bool ok = callClip(g, sel, pl, opt, m, err);
    TASK_CHECK(!ok);
    TASK_CHECK(!err.empty());
    return 0;
}

// ===========================================================================
// topology group
// ===========================================================================

static int topology_shared_edges_match(void) {
    TestMesh g = makeGrid(7, 7, curvedA, UV_SEAM_ISLANDS);
    std::vector<int> sel = blockSelection(g, 1, 1, 4, 4);
    ClipPlane pl{ { 0.25, -0.15, 1.0 }, -0.15 };
    ClipOptions opt = defaultOpt(1e-3, 1e-8, 18);
    ClipMesh m; std::string err;
    TASK_CHECK(callClip(g, sel, pl, opt, m, err));
    std::string report;
    TASK_CHECK(checkEdgeCoordination(*g.ref, m, report));
    if (!report.empty()) std::printf("edge coordination: %s\n", report.c_str());
    auto ec = edgeIncidence(m);
    for (auto const & kv : ec) TASK_CHECK(kv.second <= 2);
    return 0;
}

static int topology_reversed_shared_edge_explicit(void) {
    Grid g;
    ClipMesh m; std::string err;
    ClipPlane pl{ { 0, 0, 1 }, 1 };
    ClipOptions opt = defaultOpt();
    TASK_CHECK(OpenSubdiv::Bfr::ClipRegularSurfaceMesh(
        *g.topology, g.positions, g.uv, { 5, 6, 9, 10 }, pl, opt, m, err));
    // Edge 16 of the Grid is (7,12): face 5 traverses 7->12 (its local edge
    // 1) while face 6 traverses 12->7 (its local edge 3): reversed sharing.
    auto const & lvl = g.topology->GetLevel(0);
    OpenSubdiv::Far::ConstIndexArray ev = lvl.GetEdgeVertices(16);
    TASK_CHECK((ev[0] == 7 && ev[1] == 12) || (ev[0] == 12 && ev[1] == 7));
    std::vector<std::pair<double, unsigned>> r5, r6;
    auto records = [&](int f, std::vector<std::pair<double, unsigned>> & out) {
        out.clear();
        OpenSubdiv::Far::ConstIndexArray fv = lvl.GetFaceVertices(f);
        int localI = -1, dir = 0;
        for (int i = 0; i < 4; ++i) {
            int va = fv[i], vb = fv[(i + 1) % 4];
            if (std::min(va, vb) == 7 && std::max(va, vb) == 12) {
                localI = i;
                dir = (va == std::min(7, 12) && vb == std::max(7, 12)) ? 1 : -1;
            }
        }
        if (localI < 0) return;
        for (size_t ti = 0; ti < m.triangles.size(); ++ti) {
            if (m.sourceFaces[ti] != f) continue;
            for (int k = 0; k < 3; ++k) {
                ClipCorner const & cc = m.corners[ti * 3 + k];
                double u = cc.parameter[0], v = cc.parameter[1], t = 0.0;
                bool on = false;
                if (localI == 0 && v == 0.0) { t = u; on = true; }
                if (localI == 1 && u == 1.0) { t = v; on = true; }
                if (localI == 2 && v == 1.0) { t = 1 - u; on = true; }
                if (localI == 3 && u == 0.0) { t = 1 - v; on = true; }
                if (on) {
                    double s = dir > 0 ? t : 1 - t;
                    out.push_back({ s, m.triangles[ti][k] });
                }
            }
        }
        std::sort(out.begin(), out.end());
        std::vector<std::pair<double, unsigned>> uniq;
        for (auto const & r : out)
            if (uniq.empty() || std::fabs(r.first - uniq.back().first) > 1e-10) uniq.push_back(r);
        out.swap(uniq);
    };
    records(5, r5);
    records(6, r6);
    TASK_CHECK(r5.size() == 2);
    TASK_CHECK(r6.size() == 2);
    for (int i = 0; i < 2; ++i) {
        TASK_CHECK(std::fabs(r5[i].first - r6[i].first) < 1e-9);
        TASK_CHECK(r5[i].second == r6[i].second);
    }
    // The generic coordinator must agree on every shared edge too.
    std::string report;
    TASK_CHECK(checkEdgeCoordination(*g.topology, m, report));
    return 0;
}

static int topology_clip_loop_is_manifold_cycle(void) {
    TestMesh g = makeGrid(9, 9, bumpB, UV_SEAM_ISLANDS);
    std::vector<int> sel = blockSelection(g, 2, 2, 4, 4);
    ClipPlane pl{ { 0, 0, 1 }, -0.5 };
    ClipOptions opt = defaultOpt(1e-3, 1e-8, 20);
    ClipMesh m; std::string err;
    TASK_CHECK(callClip(g, sel, pl, opt, m, err));
    ClipGraph cg = extractClipGraph(pl, m, 1e-6);
    TASK_CHECK(cg.clipEdgeCount > 100);
    // All clip vertices form cycles (degree 2); no dangling clip chains.
    for (unsigned v : cg.vertices) {
        auto it = cg.adj.find(v);
        TASK_CHECK(it != cg.adj.end() && it->second.size() == 2);
    }
    // Whole mesh edge incidence is 1 or 2 (no T/non-manifold use).
    auto ec = edgeIncidence(m);
    for (auto const & kv : ec) TASK_CHECK(kv.second <= 2);
    return 0;
}

static int topology_coincident_components_remain_independent(void) {
    // Two disconnected 5x5 grids occupying exactly the same coordinates,
    // with disjoint coarse vertex ids and disjoint face ids.
    int W = 5, H = 5, perComp = (W - 1) * (H - 1);
    TestMesh g;
    g.W = W; g.H = H;
    for (int comp = 0; comp < 2; ++comp)
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                g.pos.push_back(static_cast<double>(x));
                g.pos.push_back(static_cast<double>(y));
                g.pos.push_back(curvedA(x, y));
            }
    for (int comp = 0; comp < 2; ++comp) {
        int vOff = comp * W * H;
        int fOff = comp * perComp;
        for (int y = 0; y < H - 1; ++y)
            for (int x = 0; x < W - 1; ++x) {
                int f = fOff + y * (W - 1) + x;
                g.sizes.push_back(4);
                g.indices.push_back(vOff + y * W + x);
                g.indices.push_back(vOff + y * W + x + 1);
                g.indices.push_back(vOff + (y + 1) * W + x + 1);
                g.indices.push_back(vOff + (y + 1) * W + x);
                for (int k = 0; k < 4; ++k) {
                    int ux = (k == 1 || k == 2) ? 1 : 0;
                    int uy = (k >= 2) ? 1 : 0;
                    g.uvIndices.push_back(static_cast<int>(g.uvIndices.size()));
                    g.uv.push_back((f % (W - 1)) * 10.0 + ux);
                    g.uv.push_back((f / (W - 1)) * 10.0 + uy);
                }
            }
    }
    g.fch.numValues = 4 * 2 * perComp;
    g.fch.valueIndices = g.uvIndices.data();
    g.desc.numVertices = 2 * W * H;
    g.desc.numFaces = 2 * perComp;
    g.desc.numVertsPerFace = g.sizes.data();
    g.desc.vertIndicesPerFace = g.indices.data();
    g.desc.numFVarChannels = 1;
    g.desc.fvarChannels = &g.fch;
    TopologyRefinerFactory<TopologyDescriptor>::Options o(SCHEME_CATMARK);
    o.schemeOptions.SetVtxBoundaryInterpolation(Options::VTX_BOUNDARY_EDGE_ONLY);
    g.ref.reset(TopologyRefinerFactory<TopologyDescriptor>::Create(g.desc, o));
    TASK_CHECK(g.ref != nullptr);

    std::vector<int> selA = { 5, 6, 9, 10 };
    std::vector<int> selB;
    for (int f : selA) selB.push_back(f + perComp);
    std::vector<int> sel = selA;
    sel.insert(sel.end(), selB.begin(), selB.end());
    ClipPlane pl{ { 0.3, -0.2, 1.0 }, -0.05 }; // cuts both coincident sheets
    ClipOptions opt = defaultOpt(1e-3, 1e-8, 16);
    ClipMesh m; std::string err;
    TASK_CHECK(callClip(g, sel, pl, opt, m, err));
    TASK_CHECK(!m.triangles.empty());
    std::set<unsigned> idxA, idxB;
    for (size_t ti = 0; ti < m.triangles.size(); ++ti) {
        bool inA = std::find(selA.begin(), selA.end(), m.sourceFaces[ti]) != selA.end();
        for (unsigned id : m.triangles[ti]) (inA ? idxA : idxB).insert(id);
    }
    // No position index is shared between the two coincident components.
    for (unsigned id : idxA) TASK_CHECK(idxB.find(id) == idxB.end());
    TASK_CHECK(idxA.size() > 0 && idxB.size() > 0);
    // Yet their positions spatially coincide (duplicate coordinates kept).
    double minSep = 1e100;
    for (unsigned a : idxA)
        for (unsigned b : idxB) {
            auto const & p = m.positions[a];
            auto const & q = m.positions[b];
            double d = std::sqrt((p[0] - q[0]) * (p[0] - q[0]) +
                                 (p[1] - q[1]) * (p[1] - q[1]) +
                                 (p[2] - q[2]) * (p[2] - q[2]));
            minSep = std::min(minSep, d);
        }
    TASK_CHECK(minSep < 1e-9);
    // Roughly two independent copies of the geometry.
    TASK_CHECK(m.triangles.size() >= 2 * 8);
    return 0;
}

static int topology_disconnected_selection(void) {
    TestMesh g = makeGrid(9, 9, curvedA, UV_SEAM_ISLANDS);
    // Two separated 2x2 blocks with a full gap between them.
    std::vector<int> sel = { 9, 10, 17, 18, 45, 46, 53, 54 };
    ClipPlane pl{ { 0, 0, 1 }, 10.0 }; // keeps everything (z ~ small)
    ClipOptions opt = defaultOpt();
    ClipMesh m; std::string err;
    TASK_CHECK(callClip(g, sel, pl, opt, m, err));
    std::string report;
    TASK_CHECK(meshLayoutValid(m, report));
    std::set<unsigned> idxA, idxB;
    std::vector<int> blockA = { 9, 10, 17, 18 };
    for (size_t ti = 0; ti < m.triangles.size(); ++ti) {
        bool inA = std::find(blockA.begin(), blockA.end(), m.sourceFaces[ti]) != blockA.end();
        for (unsigned id : m.triangles[ti]) (inA ? idxA : idxB).insert(id);
    }
    for (unsigned id : idxA) TASK_CHECK(idxB.find(id) == idxB.end());
    TASK_CHECK(m.triangles.size() >= 16); // at least two full 2x2 blocks
    return 0;
}

// ===========================================================================
// attributes group
// ===========================================================================

static int attributes_normals_match_reference(void) {
    TestMesh g = makeGrid(5, 5, curvedA, UV_SEAM_ISLANDS);
    std::vector<int> sel = { 5, 6, 9, 10 };
    ClipPlane pl{ { 0.3, -0.2, 1.0 }, -0.05 };
    ClipOptions opt = defaultOpt(1e-3, 1e-8, 16);
    ClipMesh m; std::string err;
    TASK_CHECK(callClip(g, sel, pl, opt, m, err));
    TASK_CHECK(!m.triangles.empty());
    int checked = 0;
    for (size_t ti = 0; ti < m.triangles.size(); ++ti) {
        int f = m.sourceFaces[ti];
        int fx = f % g.fxCount(), fy = f / g.fxCount();
        for (int k = 0; k < 3; ++k) {
            ClipCorner const & cc = m.corners[ti * 3 + k];
            double P[3], Du[3], Dv[3];
            refBSpline3(g.pos, g.W, fx, fy, cc.parameter[0], cc.parameter[1], P, Du, Dv);
            double cx = Du[1] * Dv[2] - Du[2] * Dv[1];
            double cy = Du[2] * Dv[0] - Du[0] * Dv[2];
            double cz = Du[0] * Dv[1] - Du[1] * Dv[0];
            double cl = std::sqrt(cx * cx + cy * cy + cz * cz);
            TASK_CHECK(cl > 1e-12);
            double dot = cc.normal[0] * (cx / cl) + cc.normal[1] * (cy / cl) +
                         cc.normal[2] * (cz / cl);
            TASK_CHECK(dot > 0.999999);
            double nl = std::sqrt(cc.normal[0] * cc.normal[0] +
                                  cc.normal[1] * cc.normal[1] +
                                  cc.normal[2] * cc.normal[2]);
            TASK_CHECK(std::fabs(nl - 1.0) < 1e-10);
            ++checked;
        }
    }
    TASK_CHECK(checked >= 24);
    return 0;
}

static int attributes_uv_seams_preserved_and_wired(void) {
    Grid g; // per-face UV islands: every coarse edge is a UV seam
    ClipMesh m; std::string err;
    ClipPlane pl{ { 0, 0, 1 }, 1 };
    ClipOptions opt = defaultOpt();
    TASK_CHECK(OpenSubdiv::Bfr::ClipRegularSurfaceMesh(
        *g.topology, g.positions, g.uv, { 5, 6, 9, 10 }, pl, opt, m, err));

    // Independent re-evaluation of the channel-0 FVar Surface per source face
    // through a fresh factory; every stored UV must match at its parameter.
    OpenSubdiv::Bfr::RefinerSurfaceFactory<> factory(*g.topology);
    std::map<int, std::pair<OpenSubdiv::Bfr::Surface<double>, std::vector<double>>> uvSurf;
    auto getUv = [&](int f) -> std::pair<OpenSubdiv::Bfr::Surface<double> *, std::vector<double> *> {
        auto it = uvSurf.find(f);
        if (it == uvSurf.end()) {
            auto & slot = uvSurf[f];
            factory.InitFaceVaryingSurface<double>(f, &slot.first, 0);
            int n = slot.first.GetNumPatchPoints();
            slot.second.assign(static_cast<size_t>(n) * 2, 0.0);
            slot.first.PreparePatchPoints(g.uv.data(),
                OpenSubdiv::Bfr::Surface<double>::PointDescriptor(2, 2),
                slot.second.data(),
                OpenSubdiv::Bfr::Surface<double>::PointDescriptor(2, 2));
            return { &slot.first, &slot.second };
        }
        return { &it->second.first, &it->second.second };
    };
    for (size_t ti = 0; ti < m.triangles.size(); ++ti) {
        int f = m.sourceFaces[ti];
        auto [s, pp] = getUv(f);
        for (int k = 0; k < 3; ++k) {
            ClipCorner const & cc = m.corners[ti * 3 + k];
            double uv[2] = { cc.parameter[0], cc.parameter[1] };
            double tex[2];
            s->Evaluate(uv, pp->data(),
                        OpenSubdiv::Bfr::Surface<double>::PointDescriptor(2, 2), tex);
            TASK_CHECK(std::fabs(tex[0] - cc.uv[0]) < 1e-9);
            TASK_CHECK(std::fabs(tex[1] - cc.uv[1]) < 1e-9);
        }
    }

    // Seam preservation: a shared geometric position referenced by corners of
    // different faces must carry markedly different island UVs across the seam.
    std::map<unsigned, std::vector<ClipCorner const *>> posCorners;
    for (size_t ti = 0; ti < m.triangles.size(); ++ti)
        for (int k = 0; k < 3; ++k)
            posCorners[m.triangles[ti][k]].push_back(&m.corners[ti * 3 + k]);
    int seamChecks = 0;
    for (auto & kv : posCorners) {
        auto & cs = kv.second;
        for (size_t a = 0; a < cs.size(); ++a)
            for (size_t b = a + 1; b < cs.size(); ++b) {
                double du = std::fabs(cs[a]->uv[0] - cs[b]->uv[0]);
                double dv = std::fabs(cs[a]->uv[1] - cs[b]->uv[1]);
                // Grid islands are offset by 10 per face; shared-edge corners
                // from distinct faces differ by roughly 10 in one component.
                if (du > 1.0 || dv > 1.0) {
                    TASK_CHECK(du > 0.5 || dv > 0.5);
                    ++seamChecks;
                }
            }
    }
    TASK_CHECK(seamChecks > 0);
    return 0;
}

static int attributes_shared_uv_is_continuous(void) {
    TestMesh g = makeGrid(5, 5, curvedA, UV_SHARED_VERTEX);
    std::vector<int> sel = { 5, 6, 9, 10 };
    ClipPlane pl{ { 0, 0, 1 }, 10.0 }; // full retention (z small)
    ClipOptions opt = defaultOpt();
    ClipMesh m; std::string err;
    TASK_CHECK(callClip(g, sel, pl, opt, m, err));
    TASK_CHECK(!m.triangles.empty());
    // Stored UVs must match the independent shared-UV BSpline reference.
    for (size_t ti = 0; ti < m.triangles.size(); ++ti) {
        int f = m.sourceFaces[ti];
        int fx = f % g.fxCount(), fy = f / g.fxCount();
        for (int k = 0; k < 3; ++k) {
            ClipCorner const & cc = m.corners[ti * 3 + k];
            double T[2];
            refBSpline2(g.uv, g.W, fx, fy, cc.parameter[0], cc.parameter[1], T);
            TASK_CHECK(std::fabs(T[0] - cc.uv[0]) < 1e-9);
            TASK_CHECK(std::fabs(T[1] - cc.uv[1]) < 1e-9);
        }
    }
    // At a shared position, corners from adjacent faces agree on UV (no seam).
    std::map<unsigned, std::vector<ClipCorner const *>> posCorners;
    for (size_t ti = 0; ti < m.triangles.size(); ++ti)
        for (int k = 0; k < 3; ++k)
            posCorners[m.triangles[ti][k]].push_back(&m.corners[ti * 3 + k]);
    int shared = 0;
    for (auto & kv : posCorners) {
        for (size_t a = 0; a < kv.second.size(); ++a)
            for (size_t b = a + 1; b < kv.second.size(); ++b) {
                TASK_CHECK(std::fabs(kv.second[a]->uv[0] - kv.second[b]->uv[0]) < 1e-9);
                TASK_CHECK(std::fabs(kv.second[a]->uv[1] - kv.second[b]->uv[1]) < 1e-9);
                ++shared;
            }
    }
    TASK_CHECK(shared > 0);
    return 0;
}

static int attributes_failure_preserves_old_output(void) {
    // Build a good result and snapshot every field.
    TestMesh g = makeGrid(7, 7, curvedA, UV_SEAM_ISLANDS);
    std::vector<int> sel = blockSelection(g, 1, 1, 4, 4);
    ClipPlane goodPl{ { 0.25, -0.15, 1.0 }, -0.15 };
    ClipOptions goodOpt = defaultOpt(1e-3, 1e-8, 18);
    ClipMesh good; std::string goodErr;
    TASK_CHECK(callClip(g, sel, goodPl, goodOpt, good, goodErr));
    TASK_CHECK(!good.triangles.empty());
    ClipMesh snapshot = good;

    auto expectFailPreserves = [&](TestMesh * gm, std::vector<double> const * posOverride,
                                    std::vector<double> const * uvOverride,
                                    std::vector<int> const * selOverride,
                                    ClipPlane const & pl, ClipOptions const & opt,
                                    const char * label) -> bool {
        ClipMesh out = snapshot;
        std::string err;
        std::vector<double> const & pos = posOverride ? *posOverride : gm->pos;
        std::vector<double> const & uv = uvOverride ? *uvOverride : gm->uv;
        std::vector<int> const & sf = selOverride ? *selOverride : sel;
        bool ok = OpenSubdiv::Bfr::ClipRegularSurfaceMesh(
            *gm->ref, pos, uv, sf, pl, opt, out, err);
        if (ok) { std::printf("case %s unexpectedly succeeded\n", label); return false; }
        if (err.empty()) { std::printf("case %s empty error\n", label); return false; }
        if (!meshesEqual(out, snapshot)) {
            std::printf("case %s mutated caller output\n", label); return false;
        }
        return true;
    };

    ClipPlane pl = goodPl;
    // Option validation.
    TASK_CHECK(expectFailPreserves(&g, nullptr, nullptr, nullptr, pl,
                                   ClipOptions{ 0.0, 1e-8, 16 }, "tol0"));
    TASK_CHECK(expectFailPreserves(&g, nullptr, nullptr, nullptr, pl,
                                   ClipOptions{ -1.0, 1e-8, 16 }, "tolNeg"));
    TASK_CHECK(expectFailPreserves(&g, nullptr, nullptr, nullptr, pl,
                                   ClipOptions{ 1e-3, 0.0, 16 }, "ptol0"));
    TASK_CHECK(expectFailPreserves(&g, nullptr, nullptr, nullptr, pl,
                                   ClipOptions{ 1e-3, 1e-8, 0 }, "depth0"));
    TASK_CHECK(expectFailPreserves(&g, nullptr, nullptr, nullptr, pl,
                                   ClipOptions{ 1e-3, 1e-8, 25 }, "depth25"));
    // Plane validation.
    TASK_CHECK(expectFailPreserves(&g, nullptr, nullptr, nullptr,
                                  ClipPlane{ { 0, 0, 0 }, 0 }, goodOpt, "zeroNormal"));
    TASK_CHECK(expectFailPreserves(&g, nullptr, nullptr, nullptr,
                                  ClipPlane{ { 0, std::nan(""), 1 }, 0 }, goodOpt, "nanNormal"));
    // Position / UV length and finiteness / range.
    std::vector<double> badPos = g.pos; badPos.pop_back();
    TASK_CHECK(expectFailPreserves(&g, &badPos, nullptr, nullptr, pl, goodOpt, "badPosLen"));
    std::vector<double> nanPos = g.pos; nanPos[0] = std::nan("");
    TASK_CHECK(expectFailPreserves(&g, &nanPos, nullptr, nullptr, pl, goodOpt, "nanPos"));
    std::vector<double> bigPos = g.pos; bigPos[0] = 20.0;
    TASK_CHECK(expectFailPreserves(&g, &bigPos, nullptr, nullptr, pl, goodOpt, "bigCoord"));
    std::vector<double> badUv = g.uv; badUv.pop_back();
    TASK_CHECK(expectFailPreserves(&g, nullptr, &badUv, nullptr, pl, goodOpt, "badUvLen"));
    std::vector<double> nanUv = g.uv; nanUv[0] = std::nan("");
    TASK_CHECK(expectFailPreserves(&g, nullptr, &nanUv, nullptr, pl, goodOpt, "nanUv"));
    // Selection validation.
    std::vector<int> badFace = { 999 };
    TASK_CHECK(expectFailPreserves(&g, nullptr, nullptr, &badFace, pl, goodOpt, "faceRange"));
    std::vector<int> dupSel = { 7, 7, 8 };
    TASK_CHECK(expectFailPreserves(&g, nullptr, nullptr, &dupSel, pl, goodOpt, "dupFaces"));

    // Triangle-only cage.
    {
        TestMesh t;
        t.W = 2; t.H = 2;
        t.pos = { 0, 0, 0, 1, 0, 0, 0, 1, 0 };
        t.sizes = { 3 }; t.indices = { 0, 1, 2 };
        t.uvIndices = { 0, 1, 2 }; t.uv = { 0, 0, 1, 0, 0, 1 };
        t.fch.numValues = 3; t.fch.valueIndices = t.uvIndices.data();
        t.desc.numVertices = 3; t.desc.numFaces = 1;
        t.desc.numVertsPerFace = t.sizes.data();
        t.desc.vertIndicesPerFace = t.indices.data();
        t.desc.numFVarChannels = 1; t.desc.fvarChannels = &t.fch;
        TopologyRefinerFactory<TopologyDescriptor>::Options o(SCHEME_CATMARK);
        t.ref.reset(TopologyRefinerFactory<TopologyDescriptor>::Create(t.desc, o));
        std::vector<int> sf = { 0 };
        ClipMesh out = snapshot; std::string err;
        bool ok = OpenSubdiv::Bfr::ClipRegularSurfaceMesh(
            *t.ref, t.pos, t.uv, sf, pl, goodOpt, out, err);
        TASK_CHECK(!ok && !err.empty() && meshesEqual(out, snapshot));
    }

    // Explicit interior crease.
    {
        TestMesh c = makeGrid(5, 5, [](int, int) { return 0.0; }, UV_SEAM_ISLANDS);
        c.creasePairs = { 7, 12 };
        c.creaseWeights = { 2.0f };
        // Rebuild refiner with the crease arrays wired.
        c.desc.numCreases = 1;
        c.desc.creaseVertexIndexPairs = c.creasePairs.data();
        c.desc.creaseWeights = c.creaseWeights.data();
        TopologyRefinerFactory<TopologyDescriptor>::Options o(SCHEME_CATMARK);
        o.schemeOptions.SetVtxBoundaryInterpolation(Options::VTX_BOUNDARY_EDGE_ONLY);
        c.ref.reset(TopologyRefinerFactory<TopologyDescriptor>::Create(c.desc, o));
        std::vector<int> sf = { 5, 6, 9, 10 };
        ClipMesh out = snapshot; std::string err;
        bool ok = OpenSubdiv::Bfr::ClipRegularSurfaceMesh(
            *c.ref, c.pos, c.uv, sf, ClipPlane{ { 0, 0, 1 }, 1 }, goodOpt, out, err);
        TASK_CHECK(!ok && !err.empty() && meshesEqual(out, snapshot));
    }

    // Hole face.
    {
        TestMesh h = makeGrid(5, 5, [](int, int) { return 0.0; }, UV_SEAM_ISLANDS);
        h.holes = { 5 };
        h.desc.numHoles = 1;
        h.desc.holeIndices = h.holes.data();
        TopologyRefinerFactory<TopologyDescriptor>::Options o(SCHEME_CATMARK);
        o.schemeOptions.SetVtxBoundaryInterpolation(Options::VTX_BOUNDARY_EDGE_ONLY);
        h.ref.reset(TopologyRefinerFactory<TopologyDescriptor>::Create(h.desc, o));
        std::vector<int> sf = { 5, 6, 9, 10 };
        ClipMesh out = snapshot; std::string err;
        bool ok = OpenSubdiv::Bfr::ClipRegularSurfaceMesh(
            *h.ref, h.pos, h.uv, sf, ClipPlane{ { 0, 0, 1 }, 1 }, goodOpt, out, err);
        TASK_CHECK(!ok && !err.empty() && meshesEqual(out, snapshot));
    }

    // Whole selected face coplanar with the plane.
    {
        Grid g0;
        ClipMesh out = snapshot; std::string err;
        bool ok = OpenSubdiv::Bfr::ClipRegularSurfaceMesh(
            *g0.topology, g0.positions, g0.uv, { 5, 6, 9, 10 },
            ClipPlane{ { 0, 0, 1 }, 0.0 }, goodOpt, out, err);
        TASK_CHECK(!ok && !err.empty() && meshesEqual(out, snapshot));
    }

    // Plane through a coarse vertex (tilted on the flat Grid).
    {
        Grid g0;
        ClipMesh out = snapshot; std::string err;
        bool ok = OpenSubdiv::Bfr::ClipRegularSurfaceMesh(
            *g0.topology, g0.positions, g0.uv, { 5, 6, 9, 10 },
            ClipPlane{ { 1.0, 0.0, 1.0 }, -1.0 }, goodOpt, out, err);
        TASK_CHECK(!ok && !err.empty() && meshesEqual(out, snapshot));
    }

    // A closed contour on the bump with far too little depth must fail rather
    // than return an incomplete/empty mesh, and must preserve the old output.
    {
        TestMesh t = makeGrid(9, 9, bumpB, UV_SEAM_ISLANDS);
        std::vector<int> sf = blockSelection(t, 2, 2, 4, 4);
        ClipMesh out = snapshot; std::string err;
        ClipOptions shallow{ 1e-3, 1e-8, 1 };
        bool ok = OpenSubdiv::Bfr::ClipRegularSurfaceMesh(
            *t.ref, t.pos, t.uv, sf, ClipPlane{ { 0, 0, 1 }, -0.5 }, shallow, out, err);
        TASK_CHECK(!ok && !err.empty() && meshesEqual(out, snapshot));
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Registration
// ---------------------------------------------------------------------------

const struct task_case task_cases[] = {
    { "bounds", "flat_full_consumer_grid", bounds_flat_consumer_grid },
    { "bounds", "curved_cross_face", bounds_curved_cross_face },
    { "bounds", "internal_loop_same_side", bounds_internal_loop_same_side_corners },
    { "bounds", "tolerance_convergence", bounds_tolerance_convergence },
    { "bounds", "empty_selection", bounds_empty_selection },
    { "bounds", "all_rejected_empty_success", bounds_all_rejected_is_empty_success },
    { "bounds", "depth_exhaustion_fails", bounds_depth_exhaustion_fails },

    { "topology", "shared_edges_match", topology_shared_edges_match },
    { "topology", "reversed_shared_edge_explicit", topology_reversed_shared_edge_explicit },
    { "topology", "clip_loop_manifold_cycle", topology_clip_loop_is_manifold_cycle },
    { "topology", "coincident_components_independent", topology_coincident_components_remain_independent },
    { "topology", "disconnected_selection", topology_disconnected_selection },

    { "attributes", "normals_match_reference", attributes_normals_match_reference },
    { "attributes", "uv_seams_preserved_and_wired", attributes_uv_seams_preserved_and_wired },
    { "attributes", "shared_uv_continuous", attributes_shared_uv_is_continuous },
    { "attributes", "failure_preserves_old_output", attributes_failure_preserves_old_output }
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
