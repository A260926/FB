//****************************************************************************//
// volume_skin_target.cpp                                                     //
// Target task tests for the optional tetrahedral-cage volume skin path.      //
// Registered through task_support/check.h + task_cases/task_case_count; no    //
// main() here (task_support/driver.c provides it).                           //
//                                                                            //
// The canonical scene is two asymmetric tetrahedra sharing three points       //
// (a shared triangular face), with non-unit inverse bind poses, multi-bone    //
// cage/surface weights, a sparse morph target and an animation on a bone      //
// that no weight references.  Energy, directed volumes and finite-difference  //
// gradients are independently recomputed in this file as the oracle.          //
//****************************************************************************//

#include "task_support/check.h"

#include <cal3d/animation.h>
#include <cal3d/coreanimation.h>
#include <cal3d/corebone.h>
#include <cal3d/coremorphtarget.h>
#include <cal3d/corekeyframe.h>
#include <cal3d/coreskeleton.h>
#include <cal3d/coretrack.h>
#include <cal3d/mixer.h>
#include <cal3d/physique.h>
#include <cal3d/skeleton.h>
#include <cal3d/submesh.h>
#include <cal3d/volumeskin.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// Independent double-precision oracle math (written separately from the
// implementation's solver helpers).
// ---------------------------------------------------------------------------

struct V3 {
    double x = 0.0, y = 0.0, z = 0.0;
    V3() = default;
    V3(double X, double Y, double Z) : x(X), y(Y), z(Z) {}
    V3 operator+(const V3& o) const { return V3(x + o.x, y + o.y, z + o.z); }
    V3 operator-(const V3& o) const { return V3(x - o.x, y - o.y, z - o.z); }
    V3 operator*(double s) const { return V3(x * s, y * s, z * s); }
    V3& operator+=(const V3& o) { x += o.x; y += o.y; z += o.z; return *this; }
};

inline double vdot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 vcross(const V3& a, const V3& b) {
    return V3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
inline double vlen(const V3& a) { return std::sqrt(vdot(a, a)); }
inline V3 vfrom(const CalVector& p) { return V3(p.x, p.y, p.z); }

double vtet(const V3& a, const V3& b, const V3& c, const V3& d) {
    return vdot(b - a, vcross(c - a, d - a)) / 6.0;
}

double oracleEnergy(const std::vector<V3>& x, const std::vector<V3>& y,
                     const std::vector<std::array<size_t, 4>>& cells,
                     const std::vector<double>& restV, double lamL2) {
    double e = 0.0;
    for (size_t i = 0; i < x.size(); ++i) {
        V3 d = x[i] - y[i];
        e += 0.5 * vdot(d, d);
    }
    for (size_t t = 0; t < cells.size(); ++t) {
        const auto& c = cells[t];
        double r = vtet(x[c[0]], x[c[1]], x[c[2]], x[c[3]]) / restV[t] - 1.0;
        e += 0.5 * lamL2 * r * r;
    }
    return e;
}

void oracleGradient(const std::vector<V3>& x, const std::vector<V3>& y,
                    const std::vector<std::array<size_t, 4>>& cells,
                    const std::vector<double>& restV, double lamL2,
                    std::vector<V3>& g) {
    g.assign(x.size(), V3());
    for (size_t i = 0; i < x.size(); ++i) g[i] = x[i] - y[i];
    for (size_t t = 0; t < cells.size(); ++t) {
        const auto& c = cells[t];
        V3 u = x[c[1]] - x[c[0]];
        V3 v = x[c[2]] - x[c[0]];
        V3 w = x[c[3]] - x[c[0]];
        double vol = vdot(u, vcross(v, w)) / 6.0;
        double r = vol / restV[t] - 1.0;
        double k = lamL2 * r / restV[t];
        V3 gb = vcross(v, w) * (1.0 / 6.0);
        V3 gc = vcross(w, u) * (1.0 / 6.0);
        V3 gd = vcross(u, v) * (1.0 / 6.0);
        g[c[0]] += (gb + gc + gd) * (-k);
        g[c[1]] += gb * k;
        g[c[2]] += gc * k;
        g[c[3]] += gd * k;
    }
}

// Central-difference gradient, one coordinate at a time.
std::vector<V3> oracleFdGradient(const std::vector<V3>& x, const std::vector<V3>& y,
                                 const std::vector<std::array<size_t, 4>>& cells,
                                 const std::vector<double>& restV, double lamL2,
                                 double h = 1.0e-5) {
    std::vector<V3> g(x.size());
    for (size_t i = 0; i < x.size(); ++i) {
        for (int axis = 0; axis < 3; ++axis) {
            std::vector<V3> xp = x, xm = x;
            double* pp = &xp[i].x + axis;
            double* pm = &xm[i].x + axis;
            *pp += h;
            *pm -= h;
            double ep = oracleEnergy(xp, y, cells, restV, lamL2);
            double em = oracleEnergy(xm, y, cells, restV, lamL2);
            double grad = (ep - em) / (2.0 * h);
            if (axis == 0) g[i].x = grad;
            else if (axis == 1) g[i].y = grad;
            else g[i].z = grad;
        }
    }
    return g;
}

std::vector<V3> oracleY(const CalVolumeCage& cage, const CalSkeleton& sk) {
    std::vector<V3> y(cage.rest.size(), V3());
    for (size_t i = 0; i < cage.rest.size(); ++i) {
        V3 p = vfrom(cage.rest[i]);
        for (const CalCoreSubmesh::Influence& inf : cage.weights[i]) {
            const BoneTransform& m = sk.boneTransforms[inf.boneId];
            V3 tp(
                static_cast<double>(m.rowx.x) * p.x + static_cast<double>(m.rowx.y) * p.y
                    + static_cast<double>(m.rowx.z) * p.z + static_cast<double>(m.rowx.w),
                static_cast<double>(m.rowy.x) * p.x + static_cast<double>(m.rowy.y) * p.y
                    + static_cast<double>(m.rowy.z) * p.z + static_cast<double>(m.rowy.w),
                static_cast<double>(m.rowz.x) * p.x + static_cast<double>(m.rowz.y) * p.y
                    + static_cast<double>(m.rowz.z) * p.z + static_cast<double>(m.rowz.w));
            y[i] += tp * static_cast<double>(inf.weight);
        }
    }
    return y;
}

double cageMaxEdge(const CalVolumeCage& cage) {
    double L = 0.0;
    for (const auto& cell : cage.cells) {
        V3 p[4] = {vfrom(cage.rest[cell[0]]), vfrom(cage.rest[cell[1]]),
                   vfrom(cage.rest[cell[2]]), vfrom(cage.rest[cell[3]])};
        for (int k = 0; k < 4; ++k)
            for (int j = k + 1; j < 4; ++j) L = std::max(L, vlen(p[k] - p[j]));
    }
    return L;
}

std::vector<double> cageRestVolumes(const CalVolumeCage& cage) {
    std::vector<double> v(cage.cells.size());
    for (size_t t = 0; t < cage.cells.size(); ++t) {
        const auto& c = cage.cells[t];
        v[t] = vtet(vfrom(cage.rest[c[0]]), vfrom(cage.rest[c[1]]),
                    vfrom(cage.rest[c[2]]), vfrom(cage.rest[c[3]]));
    }
    return v;
}

double scaleOf(const std::vector<V3>& y, double L) {
    double s = 0.0;
    for (const V3& p : y) s += vdot(p, p);
    return std::max(L, std::sqrt(s));
}

bool nearD(double a, double b, double eps) { return std::fabs(a - b) <= eps; }

// ---------------------------------------------------------------------------
// Canonical scene: two asymmetric tetrahedra sharing cage points 0,1,2.
//
//   P0=(0,0,0)  P1=(2,0,0)   P2=(0,2,0)  (shared triangular face, z=0)
//   P3=(0.35,0.55,1.45)     upper apex (+z) of cell t0 = {0,1,2,3}
//   P4=(-0.45,0.35,-1.25)   lower apex (-z) of cell t1 = {0,2,1,4}
// Both stored orderings have strictly positive directed volume.
// ---------------------------------------------------------------------------

constexpr size_t BONE_COUNT = 4;
const char* const MORPH_NAME = "sparse.lift";

struct Scene {
    std::shared_ptr<CalCoreSkeleton> core;
    std::shared_ptr<CalCoreSubmesh> mesh;
    CalVolumeCage cage;
    std::vector<V3> restD;
    double L = 0.0;
};

CalCoreSubmesh::InfluenceVector oneInfluence(unsigned bone, float weight) {
    CalCoreSubmesh::InfluenceVector v;
    v.push_back(CalCoreSubmesh::Influence(bone, weight, true));
    return v;
}

CalCoreSubmesh::InfluenceVector multiInfluences(
    const std::initializer_list<std::pair<unsigned, float>>& list) {
    CalCoreSubmesh::InfluenceVector v;
    size_t n = 0;
    for (const auto& item : list) {
        ++n;
        v.push_back(CalCoreSubmesh::Influence(item.first, item.second, false));
    }
    if (!v.empty()) v.back().lastInfluenceForThisVertex = 1;
    return v;
}

// Merge the barycentric-weighted corner influence lists of one cell into the
// influence list of a surface vertex (same bone weights combined).
CalCoreSubmesh::InfluenceVector embeddingInfluences(const CalVolumeCage& cage,
                                                    size_t cellId,
                                                    const std::array<double, 4>& bary) {
    std::vector<double> sums(BONE_COUNT, 0.0);
    for (size_t k = 0; k < 4; ++k) {
        if (bary[k] <= 0.0) continue;
        for (const CalCoreSubmesh::Influence& inf : cage.weights[cage.cells[cellId][k]]) {
            sums[inf.boneId] += bary[k] * static_cast<double>(inf.weight);
        }
    }
    CalCoreSubmesh::InfluenceVector result;
    std::vector<std::pair<unsigned, float>> entries;
    for (unsigned b = 0; b < BONE_COUNT; ++b) {
        if (sums[b] > 1.0e-9) entries.emplace_back(b, static_cast<float>(sums[b]));
    }
    for (size_t i = 0; i < entries.size(); ++i) {
        result.push_back(CalCoreSubmesh::Influence(
            entries[i].first, entries[i].second, i + 1 == entries.size()));
    }
    if (result.empty()) result = oneInfluence(0, 1.0f);
    return result;
}

Scene buildScene() {
    Scene scene;

    scene.restD = {V3(0.0, 0.0, 0.0), V3(2.0, 0.0, 0.0), V3(0.0, 2.0, 0.0),
                   V3(0.35, 0.55, 1.45), V3(-0.45, 0.35, -1.25)};

    CalVolumeCage& cage = scene.cage;
    for (const V3& p : scene.restD) cage.rest.emplace_back((float)p.x, (float)p.y, (float)p.z);

    // Multi-bone cage weights (every list sums to one, last flag correct).
    cage.weights.push_back(multiInfluences({{0, 0.60f}, {1, 0.20f}, {2, 0.20f}})); // P0 joint
    cage.weights.push_back(multiInfluences({{0, 0.50f}, {1, 0.50f}}));              // P1
    cage.weights.push_back(multiInfluences({{0, 0.50f}, {2, 0.50f}}));              // P2
    cage.weights.push_back(multiInfluences({{1, 0.85f}, {0, 0.15f}}));              // P3 upper
    cage.weights.push_back(multiInfluences({{2, 0.85f}, {0, 0.15f}}));              // P4 lower

    cage.cells = {{
        std::array<size_t, 4>{0, 1, 2, 3}, // t0: positive with P3 +z
        std::array<size_t, 4>{0, 2, 1, 4}, // t1: positive ordering for P4 -z
    }};

    // Surface vertices: 12 core vertices with explicit single-cell embeddings.
    // Entries: {double position, cell, barycentric}.
    struct SurfaceSpec {
        V3 pos;
        size_t cell;
        std::array<double, 4> bary;
        float normal[3];
    };
    const double inv3 = 1.0 / 3.0;
    const double inv4 = 1.0 / 4.0;
    std::vector<SurfaceSpec> surface = {
        {scene.restD[0], 0, {1, 0, 0, 0}, {0, 0, 1}},                 // m0 = P0
        {scene.restD[1], 0, {0, 1, 0, 0}, {0, 0, 1}},                 // m1 = P1
        {scene.restD[2], 0, {0, 0, 1, 0}, {0, 0, 1}},                 // m2 = P2
        {scene.restD[3], 0, {0, 0, 0, 1}, {0, 0, 1}},                 // m3 = P3
        {scene.restD[4], 1, {0, 0, 0, 1}, {0, 0, 1}},                 // m4 = P4 (t1 slot3)
        { (scene.restD[0] + scene.restD[1] + scene.restD[3]) * inv3, 0,
          {inv3, inv3, 0.0, inv3}, {0, 0, 1} },                       // m5 centroid P0P1P3
        { (scene.restD[0] + scene.restD[2] + scene.restD[4]) * inv3, 1,
          {inv3, inv3, 0.0, inv3}, {0, 0, 1} },                       // m6 centroid P0P2P4
        {scene.restD[1], 0, {0, 1, 0, 0}, {1, 0, 0}},                 // m7 UV-seam dup of P1
        {scene.restD[2], 1, {0, 1, 0, 0}, {0, 1, 0}},                 // m8 UV-seam dup of P2 (t1 slot1)
        { (scene.restD[0] + scene.restD[1] + scene.restD[2] + scene.restD[3]) * inv4, 0,
          {inv4, inv4, inv4, inv4}, {0, 0, 1} },                       // m9 isolated + degenerate face
        { V3(0.705, 0.565, 0.435), 0, {0.2, 0.3, 0.2, 0.3}, {0, 1, 0} }, // m10 embedded
        { V3(0.3875, 0.5875, -0.3125), 1, {0.25, 0.25, 0.25, 0.25}, {1, 0, 0} }, // m11 embedded t1
    };

    scene.mesh = std::make_shared<CalCoreSubmesh>(surface.size(), false, 16);
    for (size_t v = 0; v < surface.size(); ++v) {
        const SurfaceSpec& s = surface[v];
        CalCoreSubmesh::Vertex vertex;
        vertex.position = CalPoint4((float)s.pos.x, (float)s.pos.y, (float)s.pos.z, 1.0f);
        vertex.normal = CalVector4(s.normal[0], s.normal[1], s.normal[2], 0.0f);
        scene.mesh->addVertex(vertex, 0xffffffffu, embeddingInfluences(cage, s.cell, s.bary));
        cage.surface_cells.push_back(s.cell);
        cage.barycentric.push_back(s.bary);
    }

    // Triangle soup with original vertex numbering; m9 only appears in a
    // zero-area (9,9,9) face, m7/m8 are seam duplicates with their own faces.
    const int faces[][3] = {
        {0, 1, 3}, {1, 2, 3}, {2, 0, 3},
        {0, 2, 4}, {2, 1, 4}, {1, 0, 4},
        {0, 1, 5}, {1, 3, 5}, {3, 0, 5},
        {0, 2, 6}, {2, 4, 6}, {4, 0, 6},
        {7, 3, 5}, {8, 6, 4},
        {10, 1, 11}, {11, 4, 10},
        {9, 9, 9},
    };
    for (const auto& f : faces) scene.mesh->addFace(CalCoreSubmesh::Face(
        static_cast<CalIndex>(f[0]), static_cast<CalIndex>(f[1]), static_cast<CalIndex>(f[2])));

    // Sparse morph: only two vertices carry offsets.
    CalCoreMorphTarget::VertexOffsetArray offsets;
    offsets.push_back(VertexOffset(5, CalPoint4(0.0f, 0.0f, 0.30f, 1.0f),
                                   CalVector4(0.0f, 0.0f, 0.0f, 0.0f)));
    offsets.push_back(VertexOffset(9, CalPoint4(0.10f, 0.0f, 0.0f, 1.0f),
                                   CalVector4(0.0f, 0.0f, 0.0f, 0.0f)));
    scene.mesh->addMorphTarget(std::make_shared<CalCoreMorphTarget>(
        MORPH_NAME, surface.size(), offsets));

    // Skeleton: four bones in a small hierarchy, each with a non-unit inverse
    // bind pose (rotation + translation).  Bone 3 "decor" is never referenced
    // by any weight and receives the non-binding animation track.
    scene.core = std::make_shared<CalCoreSkeleton>();
    const char* names[BONE_COUNT] = {"joint", "upper", "lower", "decor"};
    for (size_t b = 0; b < BONE_COUNT; ++b) {
        auto bone = std::make_shared<CalCoreBone>(names[b], b == 0 ? -1 : 0);
        CalQuaternion q;
        q.setAxisAngle(CalVector(0.3f, 0.7f, 0.2f), 0.25f + 0.17f * static_cast<float>(b));
        CalVector t(0.12f * static_cast<float>(b + 1),
                    -0.08f * static_cast<float>(b),
                    0.18f * static_cast<float>(b + 1));
        bone->inverseBindPoseTransform = cal3d::RotateTranslate(q, t);
        scene.core->addCoreBone(bone);
    }

    scene.L = cageMaxEdge(cage);
    return scene;
}

// ---------------------------------------------------------------------------
// Palette / pose helpers.
// ---------------------------------------------------------------------------

void assignPaletteRotation(CalSkeleton& sk, unsigned bone, const V3& axis,
                           double angleRad, const V3& translation = V3()) {
    CalQuaternion q;
    q.setAxisAngle(CalVector((float)axis.x, (float)axis.y, (float)axis.z),
                   static_cast<float>(angleRad));
    cal3d::RotateTranslate rt(q, CalVector((float)translation.x, (float)translation.y,
                                           (float)translation.z));
    sk.boneTransforms[bone] = BoneTransform(rt);
}

void assignIdentityPalette(CalSkeleton& sk) {
    for (size_t b = 0; b < sk.boneTransforms.size(); ++b) {
        sk.boneTransforms[b] = BoneTransform(cal3d::RotateTranslate(CalQuaternion(), CalVector()));
    }
}

// Deterministic moderate joint bend used by the solver-focused cases:
// shared root stays identity, upper apex rotates +0.55 about Y, lower -0.45.
void applyBendPalette(CalSkeleton& sk) {
    assignIdentityPalette(sk);
    assignPaletteRotation(sk, 1, V3(0, 1, 0), 0.55);
    assignPaletteRotation(sk, 2, V3(0, 1, 0), -0.45);
}

std::shared_ptr<CalAnimation> buildBendAnimation() {
    auto clip = std::make_shared<CalCoreAnimation>();
    clip->duration = 1.0f;

    auto addTrack = [&](unsigned boneId, const CalVector& t0, const CalQuaternion& q0,
                        const CalVector& t1, const CalQuaternion& q1) {
        CalCoreTrack::KeyframeList keys;
        keys.push_back(CalCoreKeyframe(0.0f, t0, q0));
        keys.push_back(CalCoreKeyframe(1.0f, t1, q1));
        clip->tracks.push_back(CalCoreTrack(boneId, keys));
    };

    CalQuaternion qRoot;
    qRoot.setAxisAngle(CalVector(0, 1, 0), 0.12f);
    CalQuaternion qUpper;
    qUpper.setAxisAngle(CalVector(0, 1, 0), 0.50f);
    CalQuaternion qLower;
    qLower.setAxisAngle(CalVector(0, 1, 0), -0.42f);

    addTrack(0, CalVector(0, 0, 0), CalQuaternion(), CalVector(0, 0, 0), qRoot);
    addTrack(1, CalVector(0, 0, 0), CalQuaternion(), CalVector(0, 0, 0), qUpper);
    addTrack(2, CalVector(0, 0, 0), CalQuaternion(), CalVector(0, 0, 0), qLower);
    // Non-binding animation on the unreferenced decor bone.
    addTrack(3, CalVector(0, 0, 0), CalQuaternion(),
             CalVector(1.0f, 0.5f, -0.25f), CalQuaternion());

    auto anim = std::make_shared<CalAnimation>(clip, 1.0f, 0);
    anim->time = 1.0f;
    anim->rampValue = 1.0f;
    return anim;
}

// Run the production entry into an aligned/staging buffer of V*8 floats.
bool runVolume(const Scene& scene, const CalVolumeBinding& binding,
               const CalSkeleton& sk, const CalSubmesh& sm,
               const CalVolumeOptions& options, std::vector<float>& out,
               CalVolumeReport& report, std::string& error) {
    const size_t v = scene.mesh->getVertexCount();
    out.assign(v * 8, 0.0f);
    return CalPhysique::calculateVolumeVerticesAndNormals(
        sk, sm, binding, options, out.data(), out.size(), report, error);
}

void fillSentinel(std::vector<float>& out) {
    std::fill(out.begin(), out.end(), 0.123456789f);
}

bool reportIsSentinel(const CalVolumeReport& r) {
    return r.initial_energy == -777.0 && r.final_energy == -888.0
           && r.max_relative_volume_error == -999.0 && r.iterations == 12345u
           && r.cage_positions.size() == 1 && r.cage_positions[0].x == 1.0f
           && r.accepted_energies.size() == 1 && r.accepted_energies[0] == -42.0;
}

void makeSentinelReport(CalVolumeReport& r) {
    r = CalVolumeReport();
    r.initial_energy = -777.0;
    r.final_energy = -888.0;
    r.max_relative_volume_error = -999.0;
    r.iterations = 12345;
    r.cage_positions.assign(1, CalVector(1.0f, 2.0f, 3.0f));
    r.accepted_energies.assign(1, -42.0);
}

// Independent normal accumulation from the final output positions, mirroring
// the contract's normal rule (area vectors by original id, normalize, fall
// back to the production normal).
std::vector<V3> oracleNormals(const std::vector<float>& out,
                             const std::vector<float>& production,
                             const CalCoreSubmesh& mesh, double L) {
    const size_t v = mesh.getVertexCount();
    std::vector<V3> acc(v, V3());
    for (const CalCoreSubmesh::Face& f : mesh.getFaces()) {
        size_t i0 = f.vertexId[0], i1 = f.vertexId[1], i2 = f.vertexId[2];
        V3 p0(out[i0 * 8 + 0], out[i0 * 8 + 1], out[i0 * 8 + 2]);
        V3 p1(out[i1 * 8 + 0], out[i1 * 8 + 1], out[i1 * 8 + 2]);
        V3 p2(out[i2 * 8 + 0], out[i2 * 8 + 1], out[i2 * 8 + 2]);
        V3 area = vcross(p1 - p0, p2 - p0);
        acc[i0] += area; acc[i1] += area; acc[i2] += area;
    }
    const double areaZeroEps = 1.0e-12 * std::max(1.0, L * L);
    std::vector<V3> normals(v);
    for (size_t i = 0; i < v; ++i) {
        double len = vlen(acc[i]);
        if (len > areaZeroEps) {
            normals[i] = acc[i] * (1.0 / len);
        } else {
            V3 pn(production[i * 8 + 4], production[i * 8 + 5], production[i * 8 + 6]);
            double pl = vlen(pn);
            if (pl > 1.0e-12) normals[i] = pn * (1.0 / pl);
            else normals[i] = V3(0, 0, 0);
        }
    }
    return normals;
}

// ---------------------------------------------------------------------------
// Test cases
// ---------------------------------------------------------------------------

int cage_bind_canonical() {
    Scene s = buildScene();
    CalVolumeBinding b;
    std::string err;
    TASK_CHECK(b.bind(s.mesh, BONE_COUNT, s.cage, err));
    TASK_CHECK(b.bound);
    TASK_CHECK(b.mesh.get() == s.mesh.get());
    TASK_CHECK(b.bone_count == BONE_COUNT);
    TASK_CHECK(b.cage.rest.size() == 5);
    TASK_CHECK(b.cage.cells.size() == 2);
    TASK_CHECK(nearD(b.max_edge_length, s.L, 1e-12));
    std::vector<double> rv = cageRestVolumes(s.cage);
    TASK_CHECK(rv[0] > 0.0 && rv[1] > 0.0);
    TASK_CHECK(nearD(b.cell_rest_volume[0], rv[0], 1e-12));
    TASK_CHECK(b.free_points.size() == 5);

    // bind() copies the cage: mutating the caller's cage afterwards must not
    // touch the binding.
    CalVector original = b.cage.rest[0];
    s.cage.rest[0] = CalVector(999.0f, 999.0f, 999.0f);
    TASK_CHECK(b.cage.rest[0].x == original.x && b.cage.rest[0].y == original.y);

    // The fixed consumer-style minimal cage must also bind and run.
    CalVolumeCage mini;
    mini.rest = {CalVector(0, 0, 0), CalVector(1, 0, 0), CalVector(0, 1, 0), CalVector(0, 0, 1)};
    for (const auto& p : mini.rest) mini.weights.push_back(oneInfluence(0, 1.0f));
    auto miniMesh = std::make_shared<CalCoreSubmesh>(3, false, 1);
    for (size_t i = 0; i < 3; ++i) {
        CalCoreSubmesh::Vertex v;
        v.position = CalPoint4(mini.rest[i].x, mini.rest[i].y, mini.rest[i].z);
        v.normal = CalVector4(0, 0, 1);
        miniMesh->addVertex(v, 0xffffffffu, oneInfluence(0, 1.0f));
    }
    miniMesh->addFace(CalCoreSubmesh::Face(0, 1, 2));
    mini.cells.push_back({0, 1, 2, 3});
    mini.surface_cells = {0, 0, 0};
    mini.barycentric = {{{1, 0, 0, 0}}, {{0, 1, 0, 0}}, {{0, 0, 1, 0}}};
    CalVolumeBinding mb;
    TASK_CHECK(mb.bind(miniMesh, 1, mini, err));
    return 0;
}

int cage_reject_nonfinite_and_preserve() {
    Scene s = buildScene();
    CalVolumeBinding b;
    std::string err;
    TASK_CHECK(b.bind(s.mesh, BONE_COUNT, s.cage, err));
    TASK_CHECK(b.bound);

    CalVolumeCage bad = s.cage;
    bad.rest[2].x = std::numeric_limits<float>::quiet_NaN();
    TASK_CHECK(!b.bind(s.mesh, BONE_COUNT, bad, err) && !err.empty());
    TASK_CHECK(b.bound && b.cage.rest.size() == 5); // old binding survives

    bad = s.cage;
    bad.weights[0][0].weight = std::numeric_limits<float>::infinity();
    CalVolumeBinding b2;
    TASK_CHECK(!b2.bind(s.mesh, BONE_COUNT, bad, err) && !err.empty());

    bad = s.cage;
    bad.barycentric[3][0] = std::numeric_limits<double>::quiet_NaN();
    TASK_CHECK(!CalVolumeBinding().bind(s.mesh, BONE_COUNT, bad, err) && !err.empty());

    bad = s.cage;
    bad.barycentric[3][1] = std::numeric_limits<double>::infinity();
    TASK_CHECK(!CalVolumeBinding().bind(s.mesh, BONE_COUNT, bad, err) && !err.empty());
    return 0;
}

int cage_reject_weights() {
    Scene s = buildScene();
    std::string err;

    auto reject = [&](const CalVolumeCage& c, size_t bones = BONE_COUNT) {
        CalVolumeBinding b;
        return !b.bind(s.mesh, bones, c, err) && !err.empty();
    };

    CalVolumeCage bad = s.cage;
    bad.weights[1][0].weight = -0.2f; // negative (list sums to 0.8 then)
    TASK_CHECK(reject(bad));

    bad = s.cage;
    bad.weights[1] = oneInfluence(0, 0.7f); // sum != 1
    TASK_CHECK(reject(bad));

    bad = s.cage;
    bad.weights[2].push_back(CalCoreSubmesh::Influence(7, 0.1f, true)); // unknown bone
    bad.weights[2][0].lastInfluenceForThisVertex = 0;
    TASK_CHECK(reject(bad));

    // A cage that references bone id 3 is invalid against a 3-bone binding.
    bad = s.cage;
    bad.weights[4] = oneInfluence(3, 1.0f);
    TASK_CHECK(reject(bad, 3));

    bad = s.cage;
    bad.weights[0].clear(); // empty influence list
    TASK_CHECK(reject(bad));

    bad = s.cage;
    bad.weights[0][0].lastInfluenceForThisVertex = 1; // flag on first of a 3-list
    bad.weights[0][1].lastInfluenceForThisVertex = 0;
    bad.weights[0][2].lastInfluenceForThisVertex = 1;
    TASK_CHECK(reject(bad));

    bad = s.cage;
    bad.weights[3].back().lastInfluenceForThisVertex = 0; // missing terminal flag
    TASK_CHECK(reject(bad));

    // Weight sum clearly outside the 1e-6 tolerance is rejected.
    bad = s.cage;
    bad.weights[4] = multiInfluences({{2, 0.86f}, {0, 0.15f}}); // sum 1.01
    TASK_CHECK(reject(bad));
    return 0;
}

int cage_reject_tetra_geometry() {
    Scene s = buildScene();
    std::string err;

    CalVolumeCage bad = s.cage;
    bad.cells[0][2] = 1; // repeated corner (cell {0,1,1,3})
    TASK_CHECK(!CalVolumeBinding().bind(s.mesh, BONE_COUNT, bad, err) && !err.empty());

    bad = s.cage;
    bad.cells[1][3] = 99; // index out of range
    TASK_CHECK(!CalVolumeBinding().bind(s.mesh, BONE_COUNT, bad, err) && !err.empty());

    bad = s.cage;
    bad.cells[0] = {0, 2, 1, 3}; // reversed ordering -> negative directed volume
    TASK_CHECK(!CalVolumeBinding().bind(s.mesh, BONE_COUNT, bad, err) && !err.empty());

    bad = s.cage;
    bad.cells.clear(); // no tetrahedra
    TASK_CHECK(!CalVolumeBinding().bind(s.mesh, BONE_COUNT, bad, err) && !err.empty());

    TASK_CHECK(!CalVolumeBinding().bind(nullptr, BONE_COUNT, s.cage, err) && !err.empty());
    return 0;
}

int cage_reject_bary_and_pinned() {
    Scene s = buildScene();
    std::string err;

    CalVolumeCage bad = s.cage;
    bad.barycentric[0][0] = -0.1; // negative
    TASK_CHECK(!CalVolumeBinding().bind(s.mesh, BONE_COUNT, bad, err) && !err.empty());

    bad = s.cage;
    bad.barycentric[1] = {0.5, 0.5, 0.5, 0.0}; // sums to 1.5
    TASK_CHECK(!CalVolumeBinding().bind(s.mesh, BONE_COUNT, bad, err) && !err.empty());

    bad = s.cage;
    bad.barycentric[5] = {0.5, 0.5, 0.0, 0.0}; // sums to 1 but reconstructs wrong point
    TASK_CHECK(!CalVolumeBinding().bind(s.mesh, BONE_COUNT, bad, err) && !err.empty());

    bad = s.cage;
    bad.surface_cells[0] = 7; // unknown cell
    TASK_CHECK(!CalVolumeBinding().bind(s.mesh, BONE_COUNT, bad, err) && !err.empty());

    bad = s.cage;
    bad.surface_cells.pop_back(); // count mismatch
    TASK_CHECK(!CalVolumeBinding().bind(s.mesh, BONE_COUNT, bad, err) && !err.empty());

    bad = s.cage;
    bad.pinned = {0, 0}; // duplicate
    TASK_CHECK(!CalVolumeBinding().bind(s.mesh, BONE_COUNT, bad, err) && !err.empty());

    bad = s.cage;
    bad.pinned = {4, 9}; // out of range
    TASK_CHECK(!CalVolumeBinding().bind(s.mesh, BONE_COUNT, bad, err) && !err.empty());
    return 0;
}

int solver_oracle_energy_volume() {
    Scene s = buildScene();
    CalVolumeBinding b;
    std::string err;
    TASK_CHECK(b.bind(s.mesh, BONE_COUNT, s.cage, err));

    CalSkeleton sk(s.core);
    applyBendPalette(sk);
    CalSubmesh sm(s.mesh); // morph weight stays 0 here

    const std::vector<V3> y = oracleY(s.cage, sk);
    const std::vector<double> rv = cageRestVolumes(s.cage);
    const double L = s.L;
    const double scale = scaleOf(y, L);
    const double lamL2 = 10.0 * L * L;

    double initialVolErr = 0.0;
    for (size_t t = 0; t < s.cage.cells.size(); ++t)
        initialVolErr = std::max(initialVolErr, std::fabs(vtet(
            y[s.cage.cells[t][0]], y[s.cage.cells[t][1]],
            y[s.cage.cells[t][2]], y[s.cage.cells[t][3]]) / rv[t] - 1.0));
    std::printf("SOLVER bend initial_max_vol_err=%.4f scale=%.4f\n", initialVolErr, scale);
    TASK_CHECK(initialVolErr > 0.05); // genuinely non-rigid bend

    CalVolumeOptions opts; // defaults: stiffness 10, tol 1e-7, 200 iters
    std::vector<float> out;
    CalVolumeReport rep;
    TASK_CHECK(runVolume(s, b, sk, sm, opts, out, rep, err));
    TASK_CHECK(rep.iterations >= 1 && rep.iterations <= 200);
    TASK_CHECK(rep.accepted_energies.size() == rep.iterations + 1);
    for (size_t i = 1; i < rep.accepted_energies.size(); ++i)
        TASK_CHECK(rep.accepted_energies[i] <= rep.accepted_energies[i - 1] + 1.0e-12);

    const double eY = oracleEnergy(y, y, s.cage.cells, rv, lamL2);
    TASK_CHECK(nearD(rep.initial_energy, eY, 1.0e-9 * std::max(1.0, std::fabs(eY))));
    TASK_CHECK(nearD(rep.accepted_energies.front(), eY, 1.0e-12));

    std::vector<V3> xf(rep.cage_positions.size());
    for (size_t i = 0; i < xf.size(); ++i) xf[i] = vfrom(rep.cage_positions[i]);
    const double eXf = oracleEnergy(xf, y, s.cage.cells, rv, lamL2);
    TASK_CHECK(nearD(rep.final_energy, eXf, 1.0e-5 * std::max(1.0, std::fabs(eXf))));
    TASK_CHECK(rep.max_relative_volume_error < initialVolErr * 0.5);
    TASK_CHECK(rep.max_relative_volume_error < 0.05);
    TASK_CHECK(nearD(rep.max_relative_volume_error,
                     [&] { double m = 0; for (size_t t = 0; t < s.cage.cells.size(); ++t)
                         m = std::max(m, std::fabs(vtet(xf[s.cage.cells[t][0]], xf[s.cage.cells[t][1]],
                             xf[s.cage.cells[t][2]], xf[s.cage.cells[t][3]]) / rv[t] - 1.0));
                         return m; }(), 1.0e-6));
    std::printf("SOLVER result iters=%zu E0=%.6g Ef=%.6g volErr %.4f->%.5f\n",
                 rep.iterations, rep.initial_energy, rep.final_energy,
                 initialVolErr, rep.max_relative_volume_error);
    return 0;
}

int solver_finite_difference_gradient() {
    Scene s = buildScene();
    CalVolumeBinding b;
    std::string err;
    TASK_CHECK(b.bind(s.mesh, BONE_COUNT, s.cage, err));
    CalSkeleton sk(s.core);
    applyBendPalette(sk);
    CalSubmesh sm(s.mesh);

    CalVolumeReport rep;
    std::vector<float> out;
    CalVolumeOptions opts;
    TASK_CHECK(runVolume(s, b, sk, sm, opts, out, rep, err));

    const std::vector<V3> y = oracleY(s.cage, sk);
    const std::vector<double> rv = cageRestVolumes(s.cage);
    const double lamL2 = opts.stiffness * s.L * s.L;
    std::vector<V3> xf(rep.cage_positions.size());
    for (size_t i = 0; i < xf.size(); ++i) xf[i] = vfrom(rep.cage_positions[i]);

    std::vector<V3> analytic;
    oracleGradient(xf, y, s.cage.cells, rv, lamL2, analytic);
    std::vector<V3> fd = oracleFdGradient(xf, y, s.cage.cells, rv, lamL2);

    double analyticNorm = 0.0, fdNorm = 0.0, maxGradDiff = 0.0;
    for (size_t i = 0; i < xf.size(); ++i) {
        analyticNorm += vdot(analytic[i], analytic[i]);
        fdNorm += vdot(fd[i], fd[i]);
        maxGradDiff = std::max(maxGradDiff, vlen(analytic[i] - fd[i]));
    }
    analyticNorm = std::sqrt(analyticNorm);
    fdNorm = std::sqrt(fdNorm);
    const double tolScale = opts.tolerance * scaleOf(y, s.L);
    std::printf("FDGRAD analytic=%.3e fd=%.3e maxdiff=%.3e stop=%.3e\n",
                analyticNorm, fdNorm, maxGradDiff, tolScale);

    // The independently written analytic gradient must agree with central FD.
    TASK_CHECK(maxGradDiff < 2.0e-5 * std::max(1.0, analyticNorm));
    // The published (float) solution is a stationary point up to float snap
    // and FD truncation; the double solution itself met the 1e-7 scale stop.
    TASK_CHECK(fdNorm < 1.0e-3 * scaleOf(y, s.L));
    TASK_CHECK(analyticNorm < 1.0e-4 * scaleOf(y, s.L));
    return 0;
}

int solver_rigid_covariance() {
    Scene s = buildScene();

    // Exact rigid test cage: every cage point has a single weight 1.0 on bone
    // 0, so one shared rigid palette maps rest to y = T*rest with no weight
    // quantization drift.  The surface embedding arrays stay valid for the
    // canonical mesh.
    CalVolumeCage rigidCage = s.cage;
    for (size_t i = 0; i < rigidCage.rest.size(); ++i)
        rigidCage.weights[i] = oneInfluence(0, 1.0f);
    CalVolumeBinding b;
    std::string err;
    TASK_CHECK(b.bind(s.mesh, BONE_COUNT, rigidCage, err));

    CalSkeleton sk(s.core);
    const V3 t(1.25, -0.5, 0.75);
    assignIdentityPalette(sk);
    assignPaletteRotation(sk, 0, V3(1, 0, 0), 0.0, t); // identity rotation + translation

    CalSubmesh sm(s.mesh);
    CalVolumeReport rep;
    std::vector<float> out;
    CalVolumeOptions opts;
    TASK_CHECK(runVolume(s, b, sk, sm, opts, out, rep, err));
    TASK_CHECK(rep.iterations == 0);
    TASK_CHECK(rep.accepted_energies.size() == 1);
    TASK_CHECK(rep.final_energy < 1.0e-9);
    TASK_CHECK(rep.max_relative_volume_error < 1.0e-6);

    const std::vector<V3> y = oracleY(rigidCage, sk);
    TASK_CHECK(y.size() == rep.cage_positions.size());
    for (size_t i = 0; i < y.size(); ++i) {
        CalVector expected((float)y[i].x, (float)y[i].y, (float)y[i].z);
        TASK_CHECK(std::fabs(rep.cage_positions[i].x - expected.x) <= 1.0e-6f);
        TASK_CHECK(std::fabs(rep.cage_positions[i].y - expected.y) <= 1.0e-6f);
        TASK_CHECK(std::fabs(rep.cage_positions[i].z - expected.z) <= 1.0e-6f);
        // Rigid covariance: y_i must equal rest_i + t to float precision.
        TASK_CHECK(std::fabs(y[i].x - (s.restD[i].x + t.x)) < 1.0e-5);
        TASK_CHECK(std::fabs(y[i].y - (s.restD[i].y + t.y)) < 1.0e-5);
        TASK_CHECK(std::fabs(y[i].z - (s.restD[i].z + t.z)) < 1.0e-5);
    }
    return 0;
}

int solver_pinned_points_fixed() {
    Scene s = buildScene();

    CalVolumeCage pinnedCage = s.cage;
    pinnedCage.pinned = {0};
    CalVolumeBinding pb;
    std::string err;
    TASK_CHECK(pb.bind(s.mesh, BONE_COUNT, pinnedCage, err));

    CalSkeleton sk(s.core);
    applyBendPalette(sk);
    CalSubmesh sm(s.mesh);
    const std::vector<V3> y = oracleY(s.cage, sk);

    CalVolumeReport rep;
    std::vector<float> out;
    CalVolumeOptions opts;
    TASK_CHECK(runVolume(s, pb, sk, sm, opts, out, rep, err));

    // Pinned point 0 is fixed exactly at its LBS y (float-published).
    CalVector y0f((float)y[0].x, (float)y[0].y, (float)y[0].z);
    TASK_CHECK(rep.cage_positions[0].x == y0f.x);
    TASK_CHECK(rep.cage_positions[0].y == y0f.y);
    TASK_CHECK(rep.cage_positions[0].z == y0f.z);

    // Free apices actually move away from y under the solve.
    double move = 0.0;
    for (size_t i = 1; i < 5; ++i) {
        V3 xf = vfrom(rep.cage_positions[i]);
        move = std::max(move, vlen(xf - y[i]));
    }
    TASK_CHECK(move > 1.0e-4);

    // All-points-pinned variant: zero iterations and positions equal y.
    CalVolumeCage allPinned = s.cage;
    allPinned.pinned = {0, 1, 2, 3, 4};
    CalVolumeBinding apb;
    TASK_CHECK(apb.bind(s.mesh, BONE_COUNT, allPinned, err));
    CalVolumeReport rep2;
    std::vector<float> out2;
    TASK_CHECK(runVolume(s, apb, sk, sm, opts, out2, rep2, err));
    TASK_CHECK(rep2.iterations == 0);
    TASK_CHECK(rep2.cage_positions.size() == 5);
    for (size_t i = 0; i < 5; ++i) {
        CalVector yf((float)y[i].x, (float)y[i].y, (float)y[i].z);
        TASK_CHECK(rep2.cage_positions[i].x == yf.x
                   && rep2.cage_positions[i].y == yf.y
                   && rep2.cage_positions[i].z == yf.z);
    }
    return 0;
}

int solver_zero_stiffness_returns_y() {
    Scene s = buildScene();
    CalVolumeBinding b;
    std::string err;
    TASK_CHECK(b.bind(s.mesh, BONE_COUNT, s.cage, err));
    CalSkeleton sk(s.core);
    applyBendPalette(sk);
    CalSubmesh sm(s.mesh);

    const std::vector<V3> y = oracleY(s.cage, sk);
    const std::vector<double> rv = cageRestVolumes(s.cage);
    double volErrY = 0.0;
    for (size_t t = 0; t < 2; ++t)
        volErrY = std::max(volErrY, std::fabs(vtet(
            y[s.cage.cells[t][0]], y[s.cage.cells[t][1]],
            y[s.cage.cells[t][2]], y[s.cage.cells[t][3]]) / rv[t] - 1.0));
    TASK_CHECK(volErrY > 0.05);

    CalVolumeOptions opts;
    opts.stiffness = 0.0;
    CalVolumeReport rep;
    std::vector<float> out;
    TASK_CHECK(runVolume(s, b, sk, sm, opts, out, rep, err));
    TASK_CHECK(rep.iterations == 0);
    TASK_CHECK(rep.accepted_energies.size() == 1);
    TASK_CHECK(rep.accepted_energies.front() == 0.0); // data term at x=y, no volume term
    TASK_CHECK(rep.final_energy < 1.0e-9);
    TASK_CHECK(nearD(rep.max_relative_volume_error, volErrY, 1.0e-6));
    for (size_t i = 0; i < 5; ++i) {
        CalVector yf((float)y[i].x, (float)y[i].y, (float)y[i].z);
        TASK_CHECK(rep.cage_positions[i].x == yf.x && rep.cage_positions[i].y == yf.y
                   && rep.cage_positions[i].z == yf.z);
    }
    return 0;
}

int solver_reject_initial_flip() {
    Scene s = buildScene();

    // Dedicated corner-weight cage: shared face -> bone 0 identity, each apex
    // -> its own bone rotated by pi about Y, which sends both apices through
    // the shared face and flips both directed volumes.
    CalVolumeCage flip = s.cage;
    flip.weights[0] = oneInfluence(0, 1.0f);
    flip.weights[1] = oneInfluence(0, 1.0f);
    flip.weights[2] = oneInfluence(0, 1.0f);
    flip.weights[3] = oneInfluence(1, 1.0f);
    flip.weights[4] = oneInfluence(2, 1.0f);
    CalVolumeBinding fb;
    std::string err;
    TASK_CHECK(fb.bind(s.mesh, BONE_COUNT, flip, err));

    CalSkeleton sk(s.core);
    assignIdentityPalette(sk);
    assignPaletteRotation(sk, 1, V3(0, 1, 0), 3.14159265358979323846);
    assignPaletteRotation(sk, 2, V3(0, 1, 0), 3.14159265358979323846);

    const std::vector<V3> y = oracleY(flip, sk);
    const std::vector<double> rv = cageRestVolumes(flip);
    double minVol = std::numeric_limits<double>::infinity();
    for (size_t t = 0; t < flip.cells.size(); ++t)
        minVol = std::min(minVol, vtet(y[flip.cells[t][0]], y[flip.cells[t][1]],
                                       y[flip.cells[t][2]], y[flip.cells[t][3]]));
    std::printf("FLIP initial min directed volume=%.4f (rest positive)\n", minVol);
    TASK_CHECK(minVol < 0.0); // the test rig really starts flipped

    CalSubmesh sm(s.mesh);
    std::vector<float> out(s.mesh->getVertexCount() * 8);
    fillSentinel(out);
    CalVolumeReport rep;
    makeSentinelReport(rep);

    CalVolumeOptions opts;
    bool ok = CalPhysique::calculateVolumeVerticesAndNormals(
        sk, sm, fb, opts, out.data(), out.size(), rep, err);
    TASK_CHECK(!ok);
    TASK_CHECK(!err.empty());
    for (float value : out) TASK_CHECK(value == 0.123456789f);
    TASK_CHECK(reportIsSentinel(rep));
    return 0;
}

int solver_iteration_budget_rollback() {
    Scene s = buildScene();
    CalVolumeBinding b;
    std::string err;
    TASK_CHECK(b.bind(s.mesh, BONE_COUNT, s.cage, err));
    CalSkeleton sk(s.core);
    applyBendPalette(sk);
    CalSubmesh sm(s.mesh);

    CalVolumeOptions opts;
    opts.tolerance = 1.0e-12; // far below what one step reaches
    opts.max_iterations = 1;

    std::vector<float> out(s.mesh->getVertexCount() * 8);
    fillSentinel(out);
    CalVolumeReport rep;
    makeSentinelReport(rep);

    bool ok = CalPhysique::calculateVolumeVerticesAndNormals(
        sk, sm, b, opts, out.data(), out.size(), rep, err);
    TASK_CHECK(!ok);
    TASK_CHECK(!err.empty());
    std::printf("BUDGET rollback error: %s\n", err.c_str());
    for (float value : out) TASK_CHECK(value == 0.123456789f);
    TASK_CHECK(reportIsSentinel(rep));

    // Same scene with a real budget converges (rollback was a budget issue,
    // not a scene rejection).
    CalVolumeOptions good;
    std::vector<float> out2;
    CalVolumeReport rep2;
    TASK_CHECK(runVolume(s, b, sk, sm, good, out2, rep2, err));
    TASK_CHECK(rep2.iterations >= 2);
    return 0;
}

int pipeline_canonical_surface_and_normals() {
    Scene s = buildScene();
    CalVolumeBinding b;
    std::string err;
    TASK_CHECK(b.bind(s.mesh, BONE_COUNT, s.cage, err));

    CalSkeleton sk(s.core);
    CalMixer mixer;
    auto anim = buildBendAnimation();
    mixer.addAnimation(anim);
    mixer.updateSkeleton(&sk, {}, {});

    CalSubmesh sm(s.mesh);
    sm.setMorphTargetWeight(MORPH_NAME, 0.6f);

    CalVolumeOptions opts;
    std::vector<float> out;
    CalVolumeReport rep;
    TASK_CHECK(runVolume(s, b, sk, sm, opts, out, rep, err));
    std::printf("PIPELINE mixer pose iters=%zu volErr=%.5f E=%.6g\n",
                rep.iterations, rep.max_relative_volume_error, rep.final_energy);
    TASK_CHECK(rep.iterations > 0);
    TASK_CHECK(rep.max_relative_volume_error < 0.1);
    TASK_CHECK(rep.cage_positions.size() == 5);
    TASK_CHECK(rep.accepted_energies.size() == rep.iterations + 1);

    // Independent legacy production skin with the same morph state/palette.
    CalSubmesh refSm(s.mesh);
    refSm.setMorphTargetWeight(MORPH_NAME, 0.6f);
    std::vector<float> ref(s.mesh->getVertexCount() * 8, 0.0f);
    CalPhysique::calculateVerticesAndNormals(sk.boneTransforms.data(), &refSm, ref.data());

    // Prove the sparse morph is actually active in the production path.
    CalSubmesh noMorphSm(s.mesh);
    std::vector<float> noMorph(s.mesh->getVertexCount() * 8, 0.0f);
    CalPhysique::calculateVerticesAndNormals(sk.boneTransforms.data(), &noMorphSm, noMorph.data());
    double morphDelta = 0.0;
    for (size_t v = 0; v < s.mesh->getVertexCount(); ++v) {
        for (int k = 0; k < 3; ++k)
            morphDelta = std::max(morphDelta,
                std::fabs(static_cast<double>(ref[v * 8 + k] - noMorph[v * 8 + k])));
    }
    TASK_CHECK(morphDelta > 1.0e-3);

    // Independent cage y and expected corrected positions from the published
    // float cage positions.
    const std::vector<V3> y = oracleY(s.cage, sk);
    std::vector<V3> xf(5);
    for (size_t i = 0; i < 5; ++i) xf[i] = vfrom(rep.cage_positions[i]);

    const size_t V = s.mesh->getVertexCount();
    for (size_t v = 0; v < V; ++v) {
        size_t cellId = s.cage.surface_cells[v];
        const auto& bary = s.cage.barycentric[v];
        const auto& cell = s.cage.cells[cellId];
        V3 correction(0, 0, 0);
        for (size_t k = 0; k < 4; ++k)
            correction += (xf[cell[k]] - y[cell[k]]) * bary[k];
        for (int k = 0; k < 3; ++k) {
            double expected = static_cast<double>(ref[v * 8 + k])
                + (k == 0 ? correction.x : k == 1 ? correction.y : correction.z);
            TASK_CHECK(std::fabs(static_cast<double>(out[v * 8 + k]) - expected) < 2.0e-5);
        }
        TASK_CHECK(out[v * 8 + 3] == 1.0f);
    }

    // Normals: independent area accumulation / fallback oracle.
    std::vector<V3> expectedN = oracleNormals(out, ref, *s.mesh, s.L);
    for (size_t v = 0; v < V; ++v) {
        for (int k = 0; k < 3; ++k) {
            float got = out[v * 8 + 4 + k];
            double exp = k == 0 ? expectedN[v].x : k == 1 ? expectedN[v].y : expectedN[v].z;
            TASK_CHECK(std::fabs(static_cast<double>(got) - exp) < 2.0e-5);
        }
        TASK_CHECK(out[v * 8 + 7] == 0.0f);
        double nl = std::sqrt(out[v * 8 + 4] * out[v * 8 + 4]
                              + out[v * 8 + 5] * out[v * 8 + 5]
                              + out[v * 8 + 6] * out[v * 8 + 6]);
        // Every vertex here either has area or a non-zero production normal.
        TASK_CHECK(std::fabs(nl - 1.0) < 2.0e-4);
    }

    // m9 is isolated apart from its zero-area (9,9,9) face: its normal must be
    // the normalized production normal (morph offset does not touch normals).
    V3 pn9(ref[9 * 8 + 4], ref[9 * 8 + 5], ref[9 * 8 + 6]);
    double pl9 = vlen(pn9);
    TASK_CHECK(pl9 > 1.0e-6);
    V3 n9 = pn9 * (1.0 / pl9);
    TASK_CHECK(std::fabs(out[9 * 8 + 4] - n9.x) < 1.0e-5);
    TASK_CHECK(std::fabs(out[9 * 8 + 5] - n9.y) < 1.0e-5);
    TASK_CHECK(std::fabs(out[9 * 8 + 6] - n9.z) < 1.0e-5);

    // Seam duplicates keep their own per-id accumulated normals: m7 only sees
    // face (7,3,5), so its normal must equal that single triangle's normalized
    // area vector rather than anything welded to m1.
    {
        V3 p0(out[7 * 8 + 0], out[7 * 8 + 1], out[7 * 8 + 2]);
        V3 p1(out[3 * 8 + 0], out[3 * 8 + 1], out[3 * 8 + 2]);
        V3 p2(out[5 * 8 + 0], out[5 * 8 + 1], out[5 * 8 + 2]);
        V3 area = vcross(p1 - p0, p2 - p0);
        V3 want = area * (1.0 / vlen(area));
        TASK_CHECK(std::fabs(out[7 * 8 + 4] - want.x) < 1.0e-5);
        TASK_CHECK(std::fabs(out[7 * 8 + 5] - want.y) < 1.0e-5);
        TASK_CHECK(std::fabs(out[7 * 8 + 6] - want.z) < 1.0e-5);
    }
    return 0;
}

int pipeline_zero_normal_kept_zero() {
    // One isolated surface vertex with an all-zero original normal and no
    // faces: geometric sum is zero and the production normal is zero too, so
    // the output normal stays exactly zero.
    auto core = std::make_shared<CalCoreSkeleton>();
    core->addCoreBone(std::make_shared<CalCoreBone>("root"));
    CalSkeleton sk(core);
    sk.resetPose();
    sk.calculateAbsolutePose();

    auto mesh = std::make_shared<CalCoreSubmesh>(1, false, 0);
    CalCoreSubmesh::Vertex v;
    v.position = CalPoint4(0.0f, 0.0f, 0.0f);
    v.normal = CalVector4(0.0f, 0.0f, 0.0f);
    mesh->addVertex(v, 0xffffffffu, oneInfluence(0, 1.0f));

    CalVolumeCage cage;
    cage.rest = {CalVector(0, 0, 0), CalVector(1, 0, 0), CalVector(0, 1, 0), CalVector(0, 0, 1)};
    for (size_t i = 0; i < 4; ++i) cage.weights.push_back(oneInfluence(0, 1.0f));
    cage.cells.push_back({0, 1, 2, 3});
    cage.surface_cells = {0};
    cage.barycentric = {{{1, 0, 0, 0}}};

    CalVolumeBinding b;
    std::string err;
    TASK_CHECK(b.bind(mesh, 1, cage, err));
    CalSubmesh sm(mesh);
    std::vector<float> out(8, -1.0f);
    CalVolumeReport rep;
    CalVolumeOptions opts;
    TASK_CHECK(CalPhysique::calculateVolumeVerticesAndNormals(
        sk, sm, b, opts, out.data(), out.size(), rep, err));
    TASK_CHECK(out[0] == 0.0f && out[1] == 0.0f && out[2] == 0.0f);
    TASK_CHECK(out[4] == 0.0f && out[5] == 0.0f && out[6] == 0.0f);
    TASK_CHECK(out[7] == 0.0f);
    return 0;
}

int pipeline_repeat_reverse_and_shared_binding() {
    Scene s = buildScene();
    CalVolumeBinding b;
    std::string err;
    TASK_CHECK(b.bind(s.mesh, BONE_COUNT, s.cage, err));

    CalSkeleton sk(s.core);
    CalMixer mixer;
    auto anim = buildBendAnimation(); // time starts at 1.0 (bend pose A)
    mixer.addAnimation(anim);

    CalSubmesh sm(s.mesh);
    sm.setMorphTargetWeight(MORPH_NAME, 0.6f);

    CalVolumeOptions opts;
    std::vector<float> outA, outB, outA2, outC, outC2, outA3;
    CalVolumeReport repA, repB, repA2, repC, repC2;

    // Pose A (bend endpoint), first call.
    mixer.updateSkeleton(&sk, {}, {});
    TASK_CHECK(runVolume(s, b, sk, sm, opts, outA, repA, err));

    // Repeat the identical query: bit-identical output and report.
    TASK_CHECK(runVolume(s, b, sk, sm, opts, outA2, repA2, err));
    TASK_CHECK(outA == outA2);
    TASK_CHECK(repA.iterations == repA2.iterations);
    TASK_CHECK(repA.initial_energy == repA2.initial_energy);
    TASK_CHECK(repA.final_energy == repA2.final_energy);
    TASK_CHECK(repA.accepted_energies == repA2.accepted_energies);
    TASK_CHECK(repA.cage_positions == repA2.cage_positions);

    // Reverse order: pose at time 0 (rest keys) must produce a different result.
    anim->time = 0.0f;
    mixer.updateSkeleton(&sk, {}, {});
    TASK_CHECK(runVolume(s, b, sk, sm, opts, outB, repB, err));
    bool different = false;
    for (size_t i = 0; i < outA.size(); ++i)
        different |= (outA[i] != outB[i]);
    TASK_CHECK(different);

    // Back to pose A: the result must reproduce the first call exactly (no
    // carried solver state or frame-to-frame warm start).
    anim->time = 1.0f;
    mixer.updateSkeleton(&sk, {}, {});
    TASK_CHECK(runVolume(s, b, sk, sm, opts, outA3, repA2, err));
    TASK_CHECK(outA == outA3);
    TASK_CHECK(repA.accepted_energies == repA2.accepted_energies);

    // Second character: own skeleton + own submesh, SAME binding/shared mesh,
    // mid pose.  Its workspace is independent.
    CalSkeleton sk2(s.core);
    CalSubmesh sm2(s.mesh);
    sm2.setMorphTargetWeight(MORPH_NAME, 0.6f);
    anim->time = 0.37f;
    mixer.updateSkeleton(&sk2, {}, {});
    TASK_CHECK(runVolume(s, b, sk2, sm2, opts, outC, repC, err));
    TASK_CHECK(runVolume(s, b, sk2, sm2, opts, outC2, repC2, err));
    TASK_CHECK(outC == outC2);
    TASK_CHECK(repC.accepted_energies == repC2.accepted_energies);

    // First character's pose-A buffer/report is still intact after the other
    // character ran.
    TASK_CHECK(outA == outA3);
    TASK_CHECK(repA.cage_positions.size() == 5);
    for (size_t i = 0; i < 5; ++i)
        TASK_CHECK(repA.cage_positions[i].x == repA2.cage_positions[i].x);

    // And returning sk1 to pose A once more still matches.
    anim->time = 1.0f;
    mixer.updateSkeleton(&sk, {}, {});
    std::vector<float> outA4;
    CalVolumeReport repA4;
    TASK_CHECK(runVolume(s, b, sk, sm, opts, outA4, repA4, err));
    TASK_CHECK(outA == outA4);
    return 0;
}

int pipeline_runtime_validation() {
    Scene s = buildScene();
    CalVolumeBinding b;
    std::string err;
    TASK_CHECK(b.bind(s.mesh, BONE_COUNT, s.cage, err));
    CalSkeleton sk(s.core);
    applyBendPalette(sk);
    CalSubmesh sm(s.mesh);
    CalVolumeOptions opts;
    const size_t V = s.mesh->getVertexCount();

    // Unbound binding.
    {
        CalVolumeBinding empty;
        std::vector<float> out(V * 8);
        CalVolumeReport rep;
        TASK_CHECK(!CalPhysique::calculateVolumeVerticesAndNormals(
            sk, sm, empty, opts, out.data(), out.size(), rep, err));
        TASK_CHECK(!err.empty());
    }

    // Bone count mismatch: a 3-bone skeleton against a 4-bone binding.
    {
        auto core3 = std::make_shared<CalCoreSkeleton>();
        for (int i = 0; i < 3; ++i)
            core3->addCoreBone(std::make_shared<CalCoreBone>("b" + std::to_string(i)));
        CalSkeleton sk3(core3);
        std::vector<float> out(V * 8);
        fillSentinel(out);
        CalVolumeReport rep;
        makeSentinelReport(rep);
        TASK_CHECK(!CalPhysique::calculateVolumeVerticesAndNormals(
            sk3, sm, b, opts, out.data(), out.size(), rep, err));
        TASK_CHECK(!err.empty());
        for (float value : out) TASK_CHECK(value == 0.123456789f);
        TASK_CHECK(reportIsSentinel(rep));
    }

    // Mesh identity mismatch: a different core submesh wrapped in its own
    // CalSubmesh.
    {
        auto other = std::make_shared<CalCoreSubmesh>(3, false, 1);
        for (size_t i = 0; i < 3; ++i) {
            CalCoreSubmesh::Vertex v;
            v.position = CalPoint4((float)i, 0, 0);
            v.normal = CalVector4(0, 0, 1);
            other->addVertex(v, 0xffffffffu, oneInfluence(0, 1.0f));
        }
        other->addFace(CalCoreSubmesh::Face(0, 1, 2));
        CalSubmesh otherSm(other);
        std::vector<float> out(V * 8);
        CalVolumeReport rep;
        TASK_CHECK(!CalPhysique::calculateVolumeVerticesAndNormals(
            sk, otherSm, b, opts, out.data(), out.size(), rep, err));
        TASK_CHECK(!err.empty());
    }

    // Output capacity too small / null pointer.
    {
        std::vector<float> small(V * 8 - 1, 0.0f);
        CalVolumeReport rep;
        TASK_CHECK(!CalPhysique::calculateVolumeVerticesAndNormals(
            sk, sm, b, opts, small.data(), small.size(), rep, err));
        TASK_CHECK(!CalPhysique::calculateVolumeVerticesAndNormals(
            sk, sm, b, opts, nullptr, V * 8, rep, err));
    }

    // Invalid solver parameters.
    {
        std::vector<float> out(V * 8);
        CalVolumeReport rep;
        CalVolumeOptions bad;
        bad.stiffness = std::numeric_limits<double>::quiet_NaN();
        TASK_CHECK(!CalPhysique::calculateVolumeVerticesAndNormals(
            sk, sm, b, bad, out.data(), out.size(), rep, err));
        bad = CalVolumeOptions(); bad.stiffness = -1.0;
        TASK_CHECK(!CalPhysique::calculateVolumeVerticesAndNormals(
            sk, sm, b, bad, out.data(), out.size(), rep, err));
        bad = CalVolumeOptions(); bad.tolerance = 0.0;
        TASK_CHECK(!CalPhysique::calculateVolumeVerticesAndNormals(
            sk, sm, b, bad, out.data(), out.size(), rep, err));
        bad = CalVolumeOptions(); bad.tolerance = std::numeric_limits<double>::infinity();
        TASK_CHECK(!CalPhysique::calculateVolumeVerticesAndNormals(
            sk, sm, b, bad, out.data(), out.size(), rep, err));
        bad = CalVolumeOptions(); bad.max_iterations = 0;
        TASK_CHECK(!CalPhysique::calculateVolumeVerticesAndNormals(
            sk, sm, b, bad, out.data(), out.size(), rep, err));
    }
    return 0;
}

int pipeline_lambda_zero_positions_match_legacy() {
    Scene s = buildScene();
    CalVolumeBinding b;
    std::string err;
    TASK_CHECK(b.bind(s.mesh, BONE_COUNT, s.cage, err));
    CalSkeleton sk(s.core);
    applyBendPalette(sk);
    CalSubmesh sm(s.mesh);
    sm.setMorphTargetWeight(MORPH_NAME, 0.6f);

    CalVolumeOptions opts;
    opts.stiffness = 0.0;
    std::vector<float> out;
    CalVolumeReport rep;
    TASK_CHECK(runVolume(s, b, sk, sm, opts, out, rep, err));

    CalSubmesh refSm(s.mesh);
    refSm.setMorphTargetWeight(MORPH_NAME, 0.6f);
    std::vector<float> ref(s.mesh->getVertexCount() * 8, 0.0f);
    CalPhysique::calculateVerticesAndNormals(sk.boneTransforms.data(), &refSm, ref.data());

    // With lambda=0 the cage solve is exactly y, so corrected positions are
    // the production (morph+LBS) positions up to float publication rounding.
    for (size_t v = 0; v < s.mesh->getVertexCount(); ++v) {
        for (int k = 0; k < 3; ++k)
            TASK_CHECK(std::fabs(out[v * 8 + k] - ref[v * 8 + k]) < 2.0e-6f);
    }
    TASK_CHECK(rep.iterations == 0);
    return 0;
}

} // namespace

// ---------------------------------------------------------------------------
// Case registration (consumed by task_support/driver.c, compiled as C++ by
// the clang++ driver line in task_support/run.sh).
// ---------------------------------------------------------------------------

const struct task_case task_cases[] = {
    {"cage", "canonical_binding_and_copy", cage_bind_canonical},
    {"cage", "nonfinite_rejection_preserves_old", cage_reject_nonfinite_and_preserve},
    {"cage", "weight_validation", cage_reject_weights},
    {"cage", "tetra_geometry_validation", cage_reject_tetra_geometry},
    {"cage", "barycentric_and_pinned_validation", cage_reject_bary_and_pinned},

    {"solver", "oracle_energy_and_volumes", solver_oracle_energy_volume},
    {"solver", "finite_difference_gradient", solver_finite_difference_gradient},
    {"solver", "rigid_covariance", solver_rigid_covariance},
    {"solver", "pinned_points_fixed", solver_pinned_points_fixed},
    {"solver", "zero_stiffness_returns_y", solver_zero_stiffness_returns_y},
    {"solver", "reject_initial_flip", solver_reject_initial_flip},
    {"solver", "iteration_budget_rollback", solver_iteration_budget_rollback},

    {"pipeline", "canonical_surface_and_normals", pipeline_canonical_surface_and_normals},
    {"pipeline", "zero_normal_kept_zero", pipeline_zero_normal_kept_zero},
    {"pipeline", "repeat_reverse_shared_binding", pipeline_repeat_reverse_and_shared_binding},
    {"pipeline", "runtime_validation", pipeline_runtime_validation},
    {"pipeline", "lambda_zero_matches_legacy_positions", pipeline_lambda_zero_positions_match_legacy},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
