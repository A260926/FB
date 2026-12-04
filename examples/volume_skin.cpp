//****************************************************************************//
// examples/volume_skin.cpp                                                   //
// Demonstrates the optional tetrahedral-cage volume correction on a small     //
// two-tetrahedron joint bend built entirely from in-code C++17 geometry.     //
//                                                                            //
// Build (see task_support/run.sh target):                                    //
//   c++ -std=c++17 -DUSE_CAL3D_WITH_CPP_11 -DIMVU_NO_INTRINSICS \          //
//       -Isrc -Ivendor/rapidxml -I. examples/volume_skin.cpp \             //
//       .task-build/volumeskin.o .task-build/libcal3d.a -o volume_skin       //
//****************************************************************************//

#include <cal3d/corebone.h>
#include <cal3d/coreskeleton.h>
#include <cal3d/skeleton.h>
#include <cal3d/submesh.h>
#include <cal3d/volumeskin.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

namespace {

struct V3 {
    double x, y, z;
    V3(double x_ = 0, double y_ = 0, double z_ = 0) : x(x_), y(y_), z(z_) {}
    V3 operator-(const V3& o) const { return V3(x - o.x, y - o.y, z - o.z); }
    V3 operator+(const V3& o) const { return V3(x + o.x, y + o.y, z + o.z); }
    V3 operator*(double s) const { return V3(x * s, y * s, z * s); }
};

double dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(const V3& a, const V3& b) {
    return V3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
double volume(const V3& a, const V3& b, const V3& c, const V3& d) {
    return dot(b - a, cross(c - a, d - a)) / 6.0;
}
double length(const V3& a) { return std::sqrt(dot(a, a)); }

CalCoreSubmesh::InfluenceVector oneBone(unsigned bone, float weight = 1.0f) {
    CalCoreSubmesh::InfluenceVector v;
    v.push_back(CalCoreSubmesh::Influence(bone, weight, true));
    return v;
}

void setRotationPalette(CalSkeleton& sk, unsigned bone, double angleY,
                        const V3& translation = V3()) {
    CalQuaternion q;
    q.setAxisAngle(CalVector(0.0f, 1.0f, 0.0f), static_cast<float>(angleY));
    cal3d::RotateTranslate rt(q, CalVector((float)translation.x, (float)translation.y,
                                           (float)translation.z));
    sk.boneTransforms[bone] = BoneTransform(rt);
}

// Independent cage LBS + worst relative volume error, used for the
// "before" number printed by the demo.
double initialVolumeError(const CalVolumeCage& cage, const CalSkeleton& sk) {
    std::vector<V3> y(cage.rest.size());
    for (size_t i = 0; i < cage.rest.size(); ++i) {
        V3 p(cage.rest[i].x, cage.rest[i].y, cage.rest[i].z);
        for (const auto& inf : cage.weights[i]) {
            const BoneTransform& m = sk.boneTransforms[inf.boneId];
            V3 tp(
                (double)m.rowx.x * p.x + (double)m.rowx.y * p.y + (double)m.rowx.z * p.z
                    + (double)m.rowx.w,
                (double)m.rowy.x * p.x + (double)m.rowy.y * p.y + (double)m.rowy.z * p.z
                    + (double)m.rowy.w,
                (double)m.rowz.x * p.x + (double)m.rowz.y * p.y + (double)m.rowz.z * p.z
                    + (double)m.rowz.w);
            y[i] = y[i] + tp * (double)inf.weight;
        }
    }
    double worst = 0.0;
    for (size_t t = 0; t < cage.cells.size(); ++t) {
        const auto& c = cage.cells[t];
        double rest = volume(V3(cage.rest[c[0]].x, cage.rest[c[0]].y, cage.rest[c[0]].z),
                             V3(cage.rest[c[1]].x, cage.rest[c[1]].y, cage.rest[c[1]].z),
                             V3(cage.rest[c[2]].x, cage.rest[c[2]].y, cage.rest[c[2]].z),
                             V3(cage.rest[c[3]].x, cage.rest[c[3]].y, cage.rest[c[3]].z));
        double now = volume(y[c[0]], y[c[1]], y[c[2]], y[c[3]]);
        worst = std::max(worst, std::fabs(now / rest - 1.0));
    }
    return worst;
}

} // namespace

int main() {
    // --- Skeleton: root joint + upper/lower bend bones, non-unit inverse bind.
    auto core = std::make_shared<CalCoreSkeleton>();
    for (unsigned b = 0; b < 3; ++b) {
        auto bone = std::make_shared<CalCoreBone>(b == 0 ? "joint" : (b == 1 ? "upper" : "lower"),
                                                  b == 0 ? -1 : 0);
        CalQuaternion q;
        q.setAxisAngle(CalVector(0.3f, 0.7f, 0.2f), 0.3f * (float)(b + 1));
        bone->inverseBindPoseTransform = cal3d::RotateTranslate(
            q, CalVector(0.1f * (float)(b + 1), 0.0f, 0.15f * (float)(b + 1)));
        core->addCoreBone(bone);
    }
    CalSkeleton skeleton(core);

    // --- Cage: two asymmetric tetrahedra sharing points 0,1,2.
    const V3 P0(0, 0, 0), P1(2, 0, 0), P2(0, 2, 0);
    const V3 P3(0.35, 0.55, 1.45), P4(-0.45, 0.35, -1.25);

    CalVolumeCage cage;
    cage.rest = {CalVector((float)P0.x, (float)P0.y, (float)P0.z),
                  CalVector((float)P1.x, (float)P1.y, (float)P1.z),
                  CalVector((float)P2.x, (float)P2.y, (float)P2.z),
                  CalVector((float)P3.x, (float)P3.y, (float)P3.z),
                  CalVector((float)P4.x, (float)P4.y, (float)P4.z)};

    auto multi = [](std::initializer_list<std::pair<unsigned, float>> ws) {
        CalCoreSubmesh::InfluenceVector v;
        size_t n = 0;
        for (auto [b, w] : ws) {
            ++n;
            v.push_back(CalCoreSubmesh::Influence(b, w, n == ws.size()));
        }
        return v;
    };
    cage.weights.push_back(multi({{0, 0.6f}, {1, 0.2f}, {2, 0.2f}}));
    cage.weights.push_back(multi({{0, 0.5f}, {1, 0.5f}}));
    cage.weights.push_back(multi({{0, 0.5f}, {2, 0.5f}}));
    cage.weights.push_back(multi({{1, 0.85f}, {0, 0.15f}}));
    cage.weights.push_back(multi({{2, 0.85f}, {0, 0.15f}}));

    cage.cells = {{
        std::array<size_t, 4>{0, 1, 2, 3},
        std::array<size_t, 4>{0, 2, 1, 4},
    }};

    // --- Surface mesh: the five cage corners plus two embedded face points.
    struct Surf { V3 p; size_t cell; std::array<double, 4> b; };
    const double i3 = 1.0 / 3.0;
    std::vector<Surf> surface = {
        {P0, 0, {1, 0, 0, 0}},
        {P1, 0, {0, 1, 0, 0}},
        {P2, 0, {0, 0, 1, 0}},
        {P3, 0, {0, 0, 0, 1}},
        {P4, 1, {0, 0, 0, 1}},
        {(P0 + P1 + P3) * i3, 0, {i3, i3, 0, i3}},
        {(P0 + P2 + P4) * i3, 1, {i3, i3, 0, i3}},
    };

    auto mesh = std::make_shared<CalCoreSubmesh>(surface.size(), false, 8);
    for (size_t v = 0; v < surface.size(); ++v) {
        const Surf& s = surface[v];
        CalCoreSubmesh::Vertex vertex;
        vertex.position = CalPoint4((float)s.p.x, (float)s.p.y, (float)s.p.z);
        vertex.normal = CalVector4(0.0f, 0.0f, 1.0f);
        // Surface weights follow the barycentric blend of the cell corners.
        std::vector<double> sums(3, 0.0);
        for (size_t k = 0; k < 4; ++k) {
            for (const auto& inf : cage.weights[cage.cells[s.cell][k]])
                sums[inf.boneId] += s.b[k] * (double)inf.weight;
        }
        CalCoreSubmesh::InfluenceVector influences;
        for (unsigned b = 0; b < 3; ++b)
            if (sums[b] > 1.0e-9)
                influences.push_back(CalCoreSubmesh::Influence(
                    b, (float)sums[b], false));
        if (!influences.empty()) influences.back().lastInfluenceForThisVertex = 1;
        else influences = oneBone(0);
        mesh->addVertex(vertex, 0xffffffffu, influences);
        cage.surface_cells.push_back(s.cell);
        cage.barycentric.push_back(s.b);
    }
    const int faces[][3] = {{0, 1, 3}, {1, 2, 3}, {2, 0, 3},
                            {0, 2, 4}, {2, 1, 4}, {1, 0, 4},
                            {0, 5, 1}, {0, 2, 6}};
    for (const auto& f : faces)
        mesh->addFace(CalCoreSubmesh::Face((CalIndex)f[0], (CalIndex)f[1], (CalIndex)f[2]));

    CalVolumeBinding binding;
    std::string error;
    if (!binding.bind(mesh, 3, cage, error)) {
        std::fprintf(stderr, "example: bind failed: %s\n", error.c_str());
        return 1;
    }

    // --- Bend pose palette (what a mixer would have produced).
    for (size_t b = 0; b < skeleton.boneTransforms.size(); ++b)
        skeleton.boneTransforms[b] = BoneTransform(
            cal3d::RotateTranslate(CalQuaternion(), CalVector()));
    setRotationPalette(skeleton, 1, 0.55);
    setRotationPalette(skeleton, 2, -0.45);

    const double before = initialVolumeError(cage, skeleton);
    std::printf("volume_skin demo: L=%.4f  initial LBS max relative volume error=%.4f\n",
                binding.max_edge_length, before);

    // --- Production volume-corrected skin entry.
    CalSubmesh submesh(mesh);
    CalVolumeOptions options; // stiffness=10, tolerance=1e-7, max_iterations=200
    CalVolumeReport report;
    std::vector<float> output(surface.size() * 8, 0.0f);
    if (!CalPhysique::calculateVolumeVerticesAndNormals(
            skeleton, submesh, binding, options, output.data(), output.size(),
            report, error)) {
        std::fprintf(stderr, "example: volume skin failed: %s\n", error.c_str());
        return 2;
    }

    const double after = report.max_relative_volume_error;
    std::printf("volume_skin demo: solved in %zu iterations, E0=%.6g E1=%.6g\n",
                report.iterations, report.initial_energy, report.final_energy);
    std::printf("volume_skin demo: corrected max relative volume error=%.5f "
                "(before=%.4f, reduction=%.1f%%)\n",
                after, before, before > 0.0 ? 100.0 * (1.0 - after / before) : 0.0);
    std::printf("volume_skin demo: first surface vertex pos=(%.4f, %.4f, %.4f) "
                "normal=(%.4f, %.4f, %.4f)\n",
                output[0], output[1], output[2], output[4], output[5], output[6]);

    // --- Convergence / quality checks the demo is meant to demonstrate.
    bool ok = report.iterations <= options.max_iterations
              && report.cage_positions.size() == cage.rest.size()
              && std::isfinite(report.final_energy)
              && after < before * 0.5
              && after < 0.05
              && report.accepted_energies.size() == report.iterations + 1;
    for (size_t i = 1; i < report.accepted_energies.size(); ++i)
        ok &= report.accepted_energies[i] <= report.accepted_energies[i - 1] + 1.0e-12;

    if (!ok) {
        std::fprintf(stderr, "example: convergence/quality checks failed\n");
        return 3;
    }
    std::puts("VOLUME_EXAMPLE_OK");
    return 0;
}
