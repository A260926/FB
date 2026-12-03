// Attribution.h — Reverse surface-to-convex-hull attribution table.
//
// Given the ORIGINAL input triangles (in input order) and a set of convex
// hulls numbered by the caller (for a V-HACD run these are the indices
// returned by IVHACD::GetConvexHull(0..N-1) for THAT decomposition
// generation), this header clips every source triangle against the real
// output hull planes and reports, per source triangle:
//
//   * every hull that shares a POSITIVE-AREA piece of the triangle,
//   * the clipped area and the fraction of the source triangle area,
//   * a deterministic primary hull (largest overlap area, ties -> smaller id),
//   * a conflict flag when two or more hulls have positive-area overlap
//     (hulls may overlap; every overlapping hull is reported),
//   * an unattributed flag when no hull covers any positive-area piece
//     (there is deliberately NO nearest-point fallback),
//   * an independent degenerate flag for zero/near-zero-area source faces.
//
// Explicit numerical rules (see Options):
//
//   1. All geometry is mapped into a scale-normalized frame
//        q = (p - O) / S ,  S = diagonal of the union AABB of the query
//        triangles and all hull vertices, O = AABB minimum.
//      Common translation leaves q unchanged; common uniform scaling of the
//      input and the hulls cancels in q.  Length tolerances are therefore
//      dimensionless and area thresholds are in q-area units; reported
//      areas are mapped back with S^2 and ratios are scale-free.
//   2. A point is treated as on/inside a hull half-space when its outward
//      signed distance s = dot(n,q) - c satisfies s <= planeEpsRel.  This is
//      the explicit "coplanar / face-contact / floating-point scale" rule:
//      closed-set semantics, so a triangle lying exactly on a hull face is
//      counted as covering that face.
//   3. A clipped polygon counts as a positive-area overlap only when it has
//      at least three non-collinear vertices AND its area is strictly greater
//      than positiveAreaRel (in normalized units).  Intersections that are
//      only a point or a line segment (edge contact), or numerically empty
//      slivers, are recorded as zero-area contacts and never produce an
//      Overlap entry.
//   4. A source triangle is degenerate when
//        |(b-a) x (c-a)| <= degenerateRel * max(|b-a|,|c-a|,|a-c|)^2
//      (exactly collinear/duplicate faces give cross product 0).
//
// The core is header-only, inline and does not depend on VHACD.h; the
// VHACD adapter and the generation-gated cache live in VHACDAttribution.h.

#ifndef ATTRIBUTION_H
#define ATTRIBUTION_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace attr {

constexpr uint32_t INVALID_HULL = 0xFFFFFFFFu;

// ---------------------------------------------------------------------------
// Small 3D vector (double precision).
// ---------------------------------------------------------------------------
struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    Vec3() = default;
    Vec3(double X, double Y, double Z) : x(X), y(Y), z(Z) {}

    Vec3 operator+(const Vec3& o) const { return Vec3(x + o.x, y + o.y, z + o.z); }
    Vec3 operator-(const Vec3& o) const { return Vec3(x - o.x, y - o.y, z - o.z); }
    Vec3 operator*(double s) const { return Vec3(x * s, y * s, z * s); }
    Vec3 operator/(double s) const { return Vec3(x / s, y / s, z / s); }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }

    double dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3 cross(const Vec3& o) const {
        return Vec3(y * o.z - z * o.y,
                    z * o.x - x * o.z,
                    x * o.y - y * o.x);
    }
    double lengthSquared() const { return x * x + y * y + z * z; }
    double length() const { return std::sqrt(lengthSquared()); }

    static double Distance(const Vec3& a, const Vec3& b) { return (a - b).length(); }
};

// A supporting plane with UNIT outward normal n and constant c such that the
// convex hull interior is the half-space  dot(n, p) <= c.
struct Plane {
    Vec3 n;
    double c = 0.0;

    double SignedDistance(const Vec3& p) const { return n.dot(p) - c; }
};

// A convex hull as a triangle mesh (the real output hull).  Either supply
// vertices + faces (planes are derived from the face triangles and oriented
// with `center` or the vertex centroid), or supply explicit outward `planes`
// (used as-is; vertices/faces may still be supplied for AABB filtering).
struct Hull {
    std::vector<Vec3> vertices;
    std::vector<std::array<uint32_t, 3>> faces;
    std::vector<Plane> planes;
    Vec3 center;                       // interior reference used to orient face planes
    bool hasCenter = false;

    static Hull FromPlanes(std::vector<Plane> explicitPlanes) {
        Hull h;
        h.planes = std::move(explicitPlanes);
        return h;
    }
};

// ---------------------------------------------------------------------------
// Tunable, scale-relative rules.  Defaults are deliberately far below any
// real geometric feature in the demo (features are >= ~1e-1 in normalized
// units) while remaining far above floating-point noise (~1e-15).
// ---------------------------------------------------------------------------
struct Options {
    // Slack (normalized length units) when deciding that a point lies on the
    // interior side of a hull plane.  Handles coplanar contact and round-off.
    double planeEpsRel = 1e-12;

    // Minimum clipped area in normalized units (area_orig / S^2) for an
    // overlap to count as POSITIVE area.  Point/edge contacts and numerical
    // slivers stay below this and are excluded.
    double positiveAreaRel = 1e-12;

    // A source triangle is degenerate when crossLen <= degenerateRel * edgeMax^2.
    double degenerateRel = 1e-14;

    // Tolerance used when classifying a zero-area clip as point vs edge.
    double collinearEpsRel = 1e-10;

    // Record zero-area point/edge contacts on TriangleResult::contacts.
    bool collectContacts = true;
};

// Normalization frame: q = (p - origin) / scale.
struct Frame {
    Vec3 origin;
    double scale = 1.0;   // union AABB diagonal S

    Vec3 ToLocal(const Vec3& p) const { return (p - origin) / scale; }
    Vec3 ToWorld(const Vec3& q) const { return origin + q * scale; }
    double AreaToWorld(double localArea) const { return localArea * scale * scale; }
};

// ---------------------------------------------------------------------------
// Result types.
// ---------------------------------------------------------------------------
struct Overlap {
    uint32_t hullId = INVALID_HULL;
    double area = 0.0;    // clipped positive area in original units^2
    double ratio = 0.0;   // area / sourceTriangleArea (0 for degenerate source)
};

struct Contact {
    enum Kind { PointContact, EdgeContact, DegenerateClip } kind = EdgeContact;
    uint32_t hullId = INVALID_HULL;
    double area = 0.0;    // always ~0 (below the positive-area gate)
};

struct TriangleResult {
    uint32_t index = 0;                 // position in the INPUT triangle order
    bool degenerate = false;             // independently flagged degenerate source face
    bool unattributed = false;          // non-degenerate but zero positive-area coverage
    bool conflict = false;              // >= 2 positive-area hull overlaps
    uint32_t primaryHull = INVALID_HULL;
    double primaryRatio = 0.0;

    std::vector<Overlap> overlaps;      // sorted: area descending, hullId ascending
    std::vector<Contact> contacts;      // zero-area point/edge contacts (diagnostic)
};

struct Report {
    uint64_t generation = 0;            // decomposition generation this table belongs to
    uint32_t hullCount = 0;
    Frame frame;
    Options options;

    std::vector<TriangleResult> triangles;  // one entry per input triangle, same order

    const TriangleResult& operator[](uint32_t i) const { return triangles[i]; }
    uint32_t Count() const { return static_cast<uint32_t>(triangles.size()); }

    // Total positive-area coverage per hull (sum of clipped areas).
    std::vector<double> AreaPerHull() const {
        std::vector<double> a(hullCount, 0.0);
        for (const auto& t : triangles)
            for (const auto& o : t.overlaps)
                if (o.hullId < hullCount) a[o.hullId] += o.area;
        return a;
    }
};

// ---------------------------------------------------------------------------
// Geometry helpers
// ---------------------------------------------------------------------------
inline double TriangleArea(const Vec3& a, const Vec3& b, const Vec3& c) {
    return 0.5 * (b - a).cross(c - a).length();
}

// Area of a (planar) polygon via the 3D shoelace/cross-sum.  The polygon is
// expected to be planar (every clip stays inside the source triangle plane).
inline double PolygonArea3D(const std::vector<Vec3>& poly) {
    if (poly.size() < 3) return 0.0;
    Vec3 sum;
    for (size_t i = 0; i < poly.size(); ++i) {
        sum += poly[i].cross(poly[(i + 1) % poly.size()]);
    }
    return 0.5 * sum.length();
}

inline Frame ComputeFrame(const std::vector<Vec3>& triangleVertices,
                           const std::vector<Hull>& hulls) {
    Vec3 mn( std::numeric_limits<double>::infinity(),
             std::numeric_limits<double>::infinity(),
             std::numeric_limits<double>::infinity());
    Vec3 mx(-std::numeric_limits<double>::infinity(),
            -std::numeric_limits<double>::infinity(),
            -std::numeric_limits<double>::infinity());
    auto eat = [&](const Vec3& p) {
        mn.x = std::min(mn.x, p.x); mn.y = std::min(mn.y, p.y); mn.z = std::min(mn.z, p.z);
        mx.x = std::max(mx.x, p.x); mx.y = std::max(mx.y, p.y); mx.z = std::max(mx.z, p.z);
    };
    for (const Vec3& p : triangleVertices) eat(p);
    for (const Hull& h : hulls)
        for (const Vec3& p : h.vertices) eat(p);

    if (!std::isfinite(mn.x)) {  // no geometry at all
        return Frame{Vec3(), 1.0};
    }
    Vec3 diag = mx - mn;
    double S = diag.length();
    if (!(S > 0.0) || !std::isfinite(S)) S = 1.0;
    return Frame{mn, S};
}

// Derive outward unit planes from a hull's face triangles, transformed into
// the normalized frame.  Coplanar triangulated faces simply yield redundant
// supporting half-spaces, which clipping handles safely.
inline std::vector<Plane> PreparePlanes(const Hull& hull, const Frame& frame) {
    std::vector<Plane> out;

    if (!hull.planes.empty()) {
        for (const Plane& pl : hull.planes) {
            Vec3 n = pl.n;
            double nl = n.length();
            if (!(nl > 0.0) || !std::isfinite(nl)) continue;
            n = n / nl;
            // dot(n, O + S q) = c  ->  dot(n, q) = (c - dot(n,O)) / S
            double cLocal = (pl.c - n.dot(frame.origin)) / frame.scale;
            out.push_back(Plane{n, cLocal});
        }
        return out;
    }

    if (hull.faces.empty() || hull.vertices.empty()) return out;

    Vec3 ref;
    if (hull.hasCenter) {
        ref = frame.ToLocal(hull.center);
    } else {
        for (const Vec3& p : hull.vertices) ref += frame.ToLocal(p);
        ref = ref / static_cast<double>(hull.vertices.size());
    }

    for (const auto& f : hull.faces) {
        if (f[0] >= hull.vertices.size() || f[1] >= hull.vertices.size() || f[2] >= hull.vertices.size())
            continue;
        Vec3 a = frame.ToLocal(hull.vertices[f[0]]);
        Vec3 b = frame.ToLocal(hull.vertices[f[1]]);
        Vec3 c = frame.ToLocal(hull.vertices[f[2]]);
        Vec3 n = (b - a).cross(c - a);
        double nl = n.length();
        if (nl <= 1e-18) continue;  // degenerate hull face
        n = n / nl;
        double cc = n.dot(a);
        // Orient outward: an interior reference point must satisfy dot(n, ref) <= cc.
        if (n.dot(ref - a) > 0.0) {
            n = n * -1.0;
            cc = n.dot(a);
        }
        out.push_back(Plane{n, cc});
    }
    return out;
}

// Remove consecutive duplicate vertices (cyclic).
inline std::vector<Vec3> CleanPolygon(std::vector<Vec3> poly, double dupEps) {
    std::vector<Vec3> out;
    for (const Vec3& p : poly) {
        if (out.empty() || (p - out.back()).lengthSquared() > dupEps * dupEps)
            out.push_back(p);
    }
    while (out.size() > 1 && (out.front() - out.back()).lengthSquared() <= dupEps * dupEps)
        out.pop_back();
    return out;
}

inline Vec3 SegmentPlaneIntersection(const Vec3& a, const Vec3& b,
                                     double sA, double sB) {
    double den = sA - sB;
    double t;
    if (std::abs(den) <= 1e-300) {
        t = 0.5;
    } else {
        t = sA / den;
    }
    t = std::max(0.0, std::min(1.0, t));
    return a + (b - a) * t;
}

// Sutherland-Hodgman clip of a planar polygon (local frame) by one outward
// half-space dot(n,q) <= c + eps.
inline std::vector<Vec3> ClipByPlane(const std::vector<Vec3>& poly,
                                     const Plane& pl, double eps) {
    std::vector<Vec3> out;
    const size_t n = poly.size();
    if (n == 0) return out;

    for (size_t i = 0; i < n; ++i) {
        const Vec3& S = poly[i];
        const Vec3& E = poly[(i + 1) % n];
        double sS = pl.SignedDistance(S);
        double sE = pl.SignedDistance(E);
        bool inS = sS <= eps;
        bool inE = sE <= eps;

        if (inS && inE) {
            out.push_back(E);
        } else if (inS && !inE) {
            out.push_back(SegmentPlaneIntersection(S, E, sS, sE));
        } else if (!inS && inE) {
            out.push_back(SegmentPlaneIntersection(S, E, sS, sE));
            out.push_back(E);
        }
    }
    return out;
}

struct ClipResult {
    std::vector<Vec3> polygonWorld;  // clipped polygon in ORIGINAL coordinates
    double area = 0.0;               // world units^2 of the cleaned clip
    bool positive = false;           // passes the positive-area gate
    Contact::Kind contactKind = Contact::EdgeContact;
};

// Classify a sub-gate clip as point / edge / thin-degenerate contact.
// A cleaned clip with one distinct location is a point contact; a collinear
// clip with two or more distinct locations is an edge (segment) contact.
inline Contact::Kind ClassifyContact(const std::vector<Vec3>& polyLocal,
                                     const Options& opt) {
    std::vector<Vec3> p = CleanPolygon(polyLocal, 1e-12);
    if (p.empty()) return Contact::PointContact;

    // Collapse any remaining near-coincident consecutive points.
    std::vector<Vec3> distinct;
    for (const Vec3& q : p) {
        if (distinct.empty() || (q - distinct.back()).length() > 1e-12)
            distinct.push_back(q);
    }
    if (distinct.size() == 1) return Contact::PointContact;

    Vec3 e0 = distinct[1] - distinct[0];
    double el = e0.length();
    if (el <= 1e-15) return Contact::PointContact;
    double tol = opt.collinearEpsRel * el;
    bool collinear = true;
    for (size_t i = 2; i < distinct.size(); ++i) {
        if ((distinct[i] - distinct[0]).cross(e0).length() > tol * el) { collinear = false; break; }
    }
    return collinear ? Contact::EdgeContact : Contact::DegenerateClip;
}

// Clip one source triangle against one hull.  `planesLocal` may be precomputed
// with PreparePlanes(hull, frame); if null it is derived on the fly.
// The returned polygon is mapped back to world coordinates so callers can
// tessellate/export the exact overlap piece.
inline ClipResult ClipTriangleToHull(const Vec3& A, const Vec3& B, const Vec3& C,
                                     const Hull& hull, const Frame& frame,
                                     const Options& opt = Options{},
                                     const std::vector<Plane>* planesLocal = nullptr) {
    ClipResult res;
    std::vector<Plane> owned;
    const std::vector<Plane>* planes = planesLocal;
    if (!planes) {
        owned = PreparePlanes(hull, frame);
        planes = &owned;
    }
    if (planes->empty()) return res;

    Vec3 a = frame.ToLocal(A), b = frame.ToLocal(B), c = frame.ToLocal(C);
    std::vector<Vec3> poly{a, b, c};

    const double eps = opt.planeEpsRel;
    for (const Plane& pl : *planes) {
        poly = ClipByPlane(poly, pl, eps);
        if (poly.empty()) break;
    }
    poly = CleanPolygon(poly, 1e-12);

    double areaLocal = PolygonArea3D(poly);
    res.area = frame.AreaToWorld(areaLocal);

    // Explicit dimensionality rule: a positive-area clip must be a genuine
    // 2D polygon (>= 3 vertices with non-trivial spread).  A point/segment
    // intersection has ~zero area and is gated out below regardless.
    bool is2D = false;
    if (poly.size() >= 3) {
        Vec3 e0 = poly[1] - poly[0];
        double el = e0.length();
        if (el > 1e-15) {
            double crossTol = opt.collinearEpsRel * el * el;
            for (size_t i = 2; i < poly.size(); ++i) {
                if ((poly[i] - poly[0]).cross(e0).length() > crossTol) {
                    is2D = true;
                    break;
                }
            }
        }
    }
    res.positive = is2D && (areaLocal > opt.positiveAreaRel) && res.area > 0.0;
    res.contactKind = ClassifyContact(poly, opt);

    res.polygonWorld.reserve(poly.size());
    for (const Vec3& q : poly) res.polygonWorld.push_back(frame.ToWorld(q));
    return res;
}

// Internal per-hull prepared data plus AABB in the local frame.
struct PreparedHull {
    std::vector<Plane> planes;
    Vec3 bmin, bmax;
};

inline std::vector<PreparedHull> PrepareHulls(const std::vector<Hull>& hulls,
                                             const Frame& frame) {
    std::vector<PreparedHull> ph;
    ph.resize(hulls.size());
    for (size_t h = 0; h < hulls.size(); ++h) {
        ph[h].planes = PreparePlanes(hulls[h], frame);
        bool have = false;
        for (const Vec3& p : hulls[h].vertices) {
            Vec3 q = frame.ToLocal(p);
            if (!have) { ph[h].bmin = ph[h].bmax = q; have = true; }
            else {
                ph[h].bmin.x = std::min(ph[h].bmin.x, q.x);
                ph[h].bmin.y = std::min(ph[h].bmin.y, q.y);
                ph[h].bmin.z = std::min(ph[h].bmin.z, q.z);
                ph[h].bmax.x = std::max(ph[h].bmax.x, q.x);
                ph[h].bmax.y = std::max(ph[h].bmax.y, q.y);
                ph[h].bmax.z = std::max(ph[h].bmax.z, q.z);
            }
        }
        if (!have) { ph[h].bmin = Vec3(0, 0, 0); ph[h].bmax = Vec3(0, 0, 0); }
    }
    return ph;
}

inline bool AABBOverlap(const Vec3& amin, const Vec3& amax,
                        const Vec3& bmin, const Vec3& bmax, double inflate) {
    return !(amax.x + inflate < bmin.x || amin.x - inflate > bmax.x ||
             amax.y + inflate < bmin.y || amin.y - inflate > bmax.y ||
             amax.z + inflate < bmin.z || amin.z - inflate > bmax.z);
}

// Core table builder.  `pointVertices` is the full vertex array referenced by
// `triangles` (indices x3); `nPoints` is accepted for API symmetry.
inline Report BuildAttribution(const double* pointVertices, uint32_t nPoints,
                               const uint32_t* triangles, uint32_t nTriangles,
                               const std::vector<Hull>& hulls,
                               const Options& opt = Options{},
                               uint64_t generation = 0) {
    (void)nPoints;
    Report report;
    report.generation = generation;
    report.hullCount = static_cast<uint32_t>(hulls.size());
    report.options = opt;

    // Gather the triangle vertices once for the normalization frame.
    std::vector<Vec3> triVerts;
    triVerts.reserve(static_cast<size_t>(nTriangles) * 3);
    std::vector<std::array<Vec3, 3>> tris(nTriangles);
    for (uint32_t i = 0; i < nTriangles; ++i) {
        uint32_t i0 = triangles[i * 3 + 0];
        uint32_t i1 = triangles[i * 3 + 1];
        uint32_t i2 = triangles[i * 3 + 2];
        auto get = [&](uint32_t idx) -> Vec3 {
            return Vec3(pointVertices[idx * 3 + 0],
                        pointVertices[idx * 3 + 1],
                        pointVertices[idx * 3 + 2]);
        };
        tris[i] = {get(i0), get(i1), get(i2)};
        triVerts.push_back(tris[i][0]);
        triVerts.push_back(tris[i][1]);
        triVerts.push_back(tris[i][2]);
    }

    report.frame = ComputeFrame(triVerts, hulls);
    const Frame& frame = report.frame;
    std::vector<PreparedHull> prepared = PrepareHulls(hulls, frame);

    report.triangles.resize(nTriangles);
    for (uint32_t ti = 0; ti < nTriangles; ++ti) {
        TriangleResult& r = report.triangles[ti];
        r.index = ti;

        const Vec3& A = tris[ti][0];
        const Vec3& B = tris[ti][1];
        const Vec3& C = tris[ti][2];

        Vec3 ab = B - A, ac = C - A;
        double crossLen = ab.cross(ac).length();
        double edgeMax = std::max(ab.length(),
                                  std::max((C - B).length(), ac.length()));
        double triArea = 0.5 * crossLen;

        // Rule 4: independent degenerate marking.
        if (crossLen <= opt.degenerateRel * edgeMax * edgeMax) {
            r.degenerate = true;
            r.unattributed = false;
            continue;
        }

        Vec3 tmin = frame.ToLocal(A), tmax = tmin;
        for (const Vec3& p : {frame.ToLocal(B), frame.ToLocal(C)}) {
            tmin.x = std::min(tmin.x, p.x); tmin.y = std::min(tmin.y, p.y); tmin.z = std::min(tmin.z, p.z);
            tmax.x = std::max(tmax.x, p.x); tmax.y = std::max(tmax.y, p.y); tmax.z = std::max(tmax.z, p.z);
        }

        for (uint32_t hi = 0; hi < hulls.size(); ++hi) {
            const PreparedHull& ph = prepared[hi];
            if (!AABBOverlap(tmin, tmax, ph.bmin, ph.bmax, opt.planeEpsRel))
                continue;

            ClipResult clip = ClipTriangleToHull(A, B, C, hulls[hi], frame, opt, &ph.planes);

            if (clip.positive && clip.area > 0.0) {
                Overlap o;
                o.hullId = hi;
                o.area = clip.area;
                o.ratio = clip.area / triArea;
                // Guard against tiny negative cancellation artifacts.
                if (o.ratio < 0.0 && o.ratio > -1e-12) o.ratio = 0.0;
                r.overlaps.push_back(o);
            } else if (opt.collectContacts && !clip.polygonWorld.empty()) {
                // Only report contacts when the clip actually reached the hull
                // boundary (a non-empty cleaned intersection).
                Contact ct;
                ct.hullId = hi;
                ct.area = clip.area;
                ct.kind = clip.contactKind;
                r.contacts.push_back(ct);
            }
        }

        // Deterministic primary: largest area, ties -> smallest hull id.
        std::sort(r.overlaps.begin(), r.overlaps.end(),
                  [](const Overlap& a, const Overlap& b) {
                      if (a.area != b.area) return a.area > b.area;
                      return a.hullId < b.hullId;
                  });
        if (!r.overlaps.empty()) {
            r.primaryHull = r.overlaps.front().hullId;
            r.primaryRatio = r.overlaps.front().ratio;
            r.conflict = r.overlaps.size() >= 2;
        } else {
            r.unattributed = true;  // explicit: never fill from nearest hull
        }
    }
    return report;
}

// Vector convenience overload.
inline Report AttributeTriangles(const std::vector<Vec3>& points,
                                 const std::vector<std::array<uint32_t, 3>>& triangles,
                                 const std::vector<Hull>& hulls,
                                 const Options& opt = Options{},
                                 uint64_t generation = 0) {
    std::vector<double> p;
    p.reserve(points.size() * 3);
    for (const Vec3& v : points) { p.push_back(v.x); p.push_back(v.y); p.push_back(v.z); }
    std::vector<uint32_t> t;
    t.reserve(triangles.size() * 3);
    for (const auto& tri : triangles) { t.push_back(tri[0]); t.push_back(tri[1]); t.push_back(tri[2]); }
    return BuildAttribution(p.data(), static_cast<uint32_t>(points.size()),
                            t.data(), static_cast<uint32_t>(triangles.size()),
                            hulls, opt, generation);
}

// ---------------------------------------------------------------------------
// Generation-gated, thread-safe attribution cache.
//
// A cache entry is published ONLY through Publish() with the generation token
// that is currently current.  BeginGeneration()/Invalidate() bump the token
// and drop any published table, so:
//   * a table computed for an older decomposition can never overwrite the
//     cache of a newer one (async completion race),
//   * Cancel()/Clean() paths call Invalidate() and old data is gone,
//   * readers always obtain a complete immutable Report snapshot via Query().
// The VHACD-level "all hulls of the same generation retrievable together"
// snapshot gate is implemented in VHACDAttribution.h.
// ---------------------------------------------------------------------------
class AttributionCache {
public:
    uint64_t BeginGeneration() {
        std::lock_guard<std::mutex> lk(mutex_);
        ++generation_;
        report_.reset();
        return generation_;
    }

    // Cancel / Clean / start of a new run all invalidate the published table.
    uint64_t Invalidate() {
        std::lock_guard<std::mutex> lk(mutex_);
        ++generation_;
        report_.reset();
        return generation_;
    }

    // Publish `report` (whose report.generation should equal `generation`) only
    // when `generation` is still the current token.  Returns false (and keeps
    // the cache unchanged) for stale generations.
    bool Publish(Report report, uint64_t generation) {
        auto shared = std::make_shared<const Report>(std::move(report));
        std::lock_guard<std::mutex> lk(mutex_);
        if (generation != generation_) return false;
        report_ = std::move(shared);
        return true;
    }

    std::shared_ptr<const Report> Query() const {
        std::lock_guard<std::mutex> lk(mutex_);
        return report_;
    }

    uint64_t CurrentGeneration() const {
        std::lock_guard<std::mutex> lk(mutex_);
        return generation_;
    }

    bool HasPublished() const {
        std::lock_guard<std::mutex> lk(mutex_);
        return report_ != nullptr;
    }

private:
    mutable std::mutex mutex_;
    uint64_t generation_ = 0;
    std::shared_ptr<const Report> report_;
};

}  // namespace attr

#endif  // ATTRIBUTION_H
