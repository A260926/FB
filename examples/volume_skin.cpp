// Demonstration of the optional tetrahedral-cage volume correction.
//
// A short, two-capsule "limb" is skinned with ordinary linear blend skinning
// and then with the volume cage.  Before the bend the cage is rigidly moved,
// so both paths agree; during the bend the fat linear-blend skin collapses
// nearby tetrahedra while the cage solve restores their volumes.
//
// Run from the repository root.  Only the C++17 standard library is used.

#include <cal3d/volumeskin.h>

#include <cal3d/corebone.h>
#include <cal3d/coreskeleton.h>
#include <cal3d/coresubmesh.h>
#include <cal3d/matrix.h>
#include <cal3d/quaternion.h>
#include <cal3d/skeleton.h>
#include <cal3d/submesh.h>
#include <cal3d/transform.h>
#include <cal3d/vector.h>
#include <cal3d/vector4.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace {

struct Vec {
    double x, y, z;
    Vec() : x(0), y(0), z(0) {}
    Vec(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}
    explicit Vec(const CalVector& v) : x(v.x), y(v.y), z(v.z) {}
};

Vec operator+(const Vec& a, const Vec& b) { return Vec(a.x + b.x, a.y + b.y, a.z + b.z); }
Vec operator-(const Vec& a, const Vec& b) { return Vec(a.x - b.x, a.y - b.y, a.z - b.z); }
Vec operator*(const Vec& a, double s) { return Vec(a.x * s, a.y * s, a.z * s); }
double dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec cross(const Vec& a, const Vec& b) {
    return Vec(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
double length(const Vec& a) { return std::sqrt(dot(a, a)); }

double tetraVolume(const Vec& a, const Vec& b, const Vec& c, const Vec& d) {
    return dot(b - a, cross(c - a, d - a)) / 6.0;
}

CalCoreSubmesh::InfluenceVector influences(
    std::initializer_list<std::pair<unsigned, float> > list) {
    CalCoreSubmesh::InfluenceVector result;
    size_t i = 0;
    for (std::initializer_list<std::pair<unsigned, float> >::const_iterator it =
             list.begin(); it != list.end(); ++it, ++i) {
        result.push_back(CalCoreSubmesh::Influence(
            it->first, it->second, i + 1 == list.size()));
    }
    return result;
}

// Six cage points: a wedge at the root and a wedge at the tip.
const CalVector kPoints[6] = {
    CalVector(0.0f, 0.0f, 0.0f),
    CalVector(0.6f, 0.0f, 0.0f),
    CalVector(0.0f, 0.6f, 0.0f),
    CalVector(0.0f, 0.0f, 1.0f),
    CalVector(0.5f, 0.5f, 1.0f),
    CalVector(0.1f, 0.1f, 1.6f),
};

std::shared_ptr<CalCoreSkeleton> buildSkeleton() {
    std::shared_ptr<CalCoreSkeleton> core = std::make_shared<CalCoreSkeleton>();
    std::shared_ptr<CalCoreBone> root = std::make_shared<CalCoreBone>("root");
    root->relativeTransform = cal3d::RotateTranslate(CalQuaternion(), CalVector(0, 0, 0));
    root->inverseBindPoseTransform = cal3d::invert(root->relativeTransform);
    core->addCoreBone(root);

    std::shared_ptr<CalCoreBone> mid = std::make_shared<CalCoreBone>("mid");
    mid->relativeTransform = cal3d::RotateTranslate(CalQuaternion(), CalVector(0, 0, 1.0f));
    mid->inverseBindPoseTransform = cal3d::invert(mid->relativeTransform);
    core->addCoreBone(mid);

    std::shared_ptr<CalCoreBone> tip = std::make_shared<CalCoreBone>("tip");
    tip->relativeTransform = cal3d::RotateTranslate(CalQuaternion(), CalVector(0, 0, 0.7f));
    tip->inverseBindPoseTransform = cal3d::invert(tip->relativeTransform);
    core->addCoreBone(tip);
    return core;
}

CalVolumeCage buildCage() {
    CalVolumeCage cage;
    for (int i = 0; i < 6; ++i) {
        cage.rest.push_back(kPoints[i]);
    }
    cage.weights.push_back(influences({ { 0u, 1.0f } }));
    cage.weights.push_back(influences({ { 0u, 0.8f }, { 1u, 0.2f } }));
    cage.weights.push_back(influences({ { 0u, 0.7f }, { 1u, 0.3f } }));
    cage.weights.push_back(influences({ { 1u, 0.4f }, { 2u, 0.6f } }));
    cage.weights.push_back(influences({ { 1u, 0.25f }, { 2u, 0.75f } }));
    cage.weights.push_back(influences({ { 2u, 1.0f } }));

    cage.cells.push_back(std::array<size_t, 4>{ { 0, 1, 2, 3 } });
    cage.cells.push_back(std::array<size_t, 4>{ { 1, 2, 3, 4 } });
    cage.cells.push_back(std::array<size_t, 4>{ { 2, 3, 4, 5 } });
    return cage;
}

// A surface ring around each end of the limb plus a few side vertices.  Fills
// the cage's surface embedding in the same order as the mesh vertices.
std::shared_ptr<CalCoreSubmesh> buildMesh(CalVolumeCage& cage) {
    struct Surface {
        size_t cell;
        std::array<double, 4> bary;
        CalVector4 normal;
    };
    const std::vector<Surface> surface = {
        { 0, { { 1.0, 0.0, 0.0, 0.0 } }, CalVector4(0, 0, 1, 0) },
        { 0, { { 0.0, 1.0, 0.0, 0.0 } }, CalVector4(0, 0, 1, 0) },
        { 0, { { 0.0, 0.0, 1.0, 0.0 } }, CalVector4(0, 0, 1, 0) },
        { 1, { { 0.0, 0.5, 0.5, 0.0 } }, CalVector4(0, 0, 1, 0) },
        { 1, { { 0.0, 0.0, 0.5, 0.5 } }, CalVector4(0, 0, 1, 0) },
        { 2, { { 0.5, 0.0, 0.0, 0.5 } }, CalVector4(0, 0, 1, 0) },
        { 2, { { 0.0, 0.0, 0.0, 1.0 } }, CalVector4(0, 0, 1, 0) },
        { 2, { { 0.0, 0.5, 0.0, 0.5 } }, CalVector4(0, 0, 1, 0) },
    };
    const std::vector<CalCoreSubmesh::InfluenceVector> surfaceWeights = {
        influences({ { 0u, 1.0f } }),
        influences({ { 0u, 0.9f }, { 1u, 0.1f } }),
        influences({ { 0u, 0.85f }, { 1u, 0.15f } }),
        influences({ { 1u, 0.7f }, { 2u, 0.3f } }),
        influences({ { 1u, 0.4f }, { 2u, 0.6f } }),
        influences({ { 2u, 1.0f } }),
        influences({ { 2u, 1.0f } }),
        influences({ { 2u, 1.0f } }),
    };

    std::shared_ptr<CalCoreSubmesh> mesh =
        std::make_shared<CalCoreSubmesh>(static_cast<int>(surface.size()), false, 6);
    for (size_t s = 0; s < surface.size(); ++s) {
        Vec p;
        for (int k = 0; k < 4; ++k) {
            p = p + Vec(cage.rest[cage.cells[surface[s].cell][k]]) * surface[s].bary[k];
        }
        CalCoreSubmesh::Vertex vertex;
        vertex.position = CalPoint4(static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z));
        vertex.normal = surface[s].normal;
        mesh->addVertex(vertex, 0xffffffffu, surfaceWeights[s]);
        cage.surface_cells.push_back(surface[s].cell);
        cage.barycentric.push_back(surface[s].bary);
    }

    // Two side strips along the limb; these are the triangles whose areas and
    // accumulated normals are checked after correction.
    mesh->addFace(CalCoreSubmesh::Face(0, 1, 3));
    mesh->addFace(CalCoreSubmesh::Face(1, 3, 5));
    mesh->addFace(CalCoreSubmesh::Face(1, 4, 5));
    mesh->addFace(CalCoreSubmesh::Face(2, 3, 6));
    mesh->addFace(CalCoreSubmesh::Face(3, 6, 7));
    mesh->addFace(CalCoreSubmesh::Face(3, 3, 7)); // degenerate; exercises fallback

    return mesh;
}

std::unique_ptr<CalSkeleton> buildSkeletonInstance(const std::shared_ptr<CalCoreSkeleton>& core) {
    std::unique_ptr<CalSkeleton> skeleton = std::make_unique<CalSkeleton>(core);
    skeleton->calculateAbsolutePose();
    return skeleton;
}

// Rotate a bone about the x axis through a pivot.  BoneTransform stores row
// vectors plus a translation column, so a rotation about a pivot p is M = R
// with t = p - R * p.
void setBoneBend(CalSkeleton& skeleton, size_t bone, float angle, const CalVector& pivot) {
    CalQuaternion rotation;
    rotation.setAxisAngle(CalVector(1.0f, 0.0f, 0.0f), angle);
    const CalMatrix matrix(rotation);
    const CalVector rotatedPivot = matrix * pivot;
    const CalVector translation(
        pivot.x - rotatedPivot.x,
        pivot.y - rotatedPivot.y,
        pivot.z - rotatedPivot.z);
    skeleton.boneTransforms[bone] = BoneTransform(matrix, translation);
}

double measureVolume(const CalVolumeCage& cage, const std::vector<CalVector>& positions) {
    double sum = 0.0;
    for (size_t t = 0; t < cage.cells.size(); ++t) {
        const std::array<size_t, 4>& c = cage.cells[t];
        sum += tetraVolume(
            Vec(positions[c[0]]), Vec(positions[c[1]]),
            Vec(positions[c[2]]), Vec(positions[c[3]]));
    }
    return sum;
}

double measureVolumeError(
    const CalVolumeCage& cage,
    const std::vector<CalVector>& rest,
    const std::vector<CalVector>& positions) {
    double worst = 0.0;
    for (size_t t = 0; t < cage.cells.size(); ++t) {
        const std::array<size_t, 4>& c = cage.cells[t];
        const double restV = tetraVolume(
            Vec(rest[c[0]]), Vec(rest[c[1]]), Vec(rest[c[2]]), Vec(rest[c[3]]));
        const double now = tetraVolume(
            Vec(positions[c[0]]), Vec(positions[c[1]]), Vec(positions[c[2]]), Vec(positions[c[3]]));
        worst = std::max(worst, std::fabs(now / restV - 1.0));
    }
    return worst;
}

} // namespace

int main() {
    const std::shared_ptr<CalCoreSkeleton> core = buildSkeleton();
    CalVolumeCage cage = buildCage();
    const std::shared_ptr<CalCoreSubmesh> mesh = buildMesh(cage);

    CalVolumeBinding binding;
    std::string error;
    if (!binding.bind(mesh, 3, cage, error)) {
        std::printf("bind failed: %s\n", error.c_str());
        return 1;
    }

    std::unique_ptr<CalSkeleton> skeleton = buildSkeletonInstance(core);
    CalSubmesh submesh(mesh);

    const size_t vertexCount = mesh->getVertexCount();
    std::vector<float> output(8 * vertexCount, 0.0f);

    CalVolumeOptions options;
    options.stiffness = 25.0;
    options.tolerance = 1e-9;
    options.max_iterations = 100;

    // Straight pose: identity transforms, so the correction is a no-op.
    for (size_t b = 0; b < 3; ++b) {
        skeleton->boneTransforms[b] = BoneTransform(
            CalVector4(1, 0, 0, 0), CalVector4(0, 1, 0, 0), CalVector4(0, 0, 1, 0));
    }
    CalVolumeReport straightReport;
    if (!CalPhysique::calculateVolumeVerticesAndNormals(
            *skeleton, submesh, binding, options,
            output.data(), output.size(), straightReport, error)) {
        std::printf("straight pose failed: %s\n", error.c_str());
        return 1;
    }
    const double straightError = straightReport.max_relative_volume_error;

    // Bend the chain about the x axis, pivoting at the joints.
    setBoneBend(*skeleton, 0, 0.0f, CalVector(0.0f, 0.0f, 0.0f));
    setBoneBend(*skeleton, 1, 0.9f, CalVector(0.0f, 0.0f, 1.0f));
    setBoneBend(*skeleton, 2, 0.7f, CalVector(0.0f, 0.0f, 1.7f));

    // Plain-skinning reference for the same pose: build a zero-stiffness run.
    CalVolumeOptions plainOptions;
    plainOptions.stiffness = 0.0;
    plainOptions.max_iterations = 1;
    CalVolumeReport plainReport;
    if (!CalPhysique::calculateVolumeVerticesAndNormals(
            *skeleton, submesh, binding, plainOptions,
            output.data(), output.size(), plainReport, error)) {
        std::printf("plain pose failed: %s\n", error.c_str());
        return 1;
    }
    const std::vector<CalVector> plainPositions = plainReport.cage_positions;
    const double plainError = measureVolumeError(cage, cage.rest, plainPositions);

    // Corrected run.
    CalVolumeReport report;
    if (!CalPhysique::calculateVolumeVerticesAndNormals(
            *skeleton, submesh, binding, options,
            output.data(), output.size(), report, error)) {
        std::printf("bend pose failed: %s\n", error.c_str());
        return 1;
    }

    bool finiteOutput = true;
    for (size_t i = 0; i < output.size(); ++i) {
        if (!std::isfinite(output[i])) {
            finiteOutput = false;
        }
    }
    if (!finiteOutput) {
        std::printf("non-finite output\n");
        return 1;
    }

    const double correctedError = report.max_relative_volume_error;
    const double plain = measureVolume(cage, plainPositions);
    const double corrected = measureVolume(cage, report.cage_positions);
    const double restTotal = measureVolume(cage, cage.rest);

    std::printf("VOLUME_SKIN_EXAMPLE\n");
    std::printf("  straight max relative volume error: %.3e\n", straightError);
    std::printf("  bend, plain LBS    volume error: %.3e (total volume %.4f)\n",
                plainError, plain);
    std::printf("  bend, cage-corrected error:     %.3e (total volume %.4f, rest %.4f)\n",
                correctedError, corrected, restTotal);
    std::printf("  accepted iterations: %zu, initial energy %.6e, final %.6e\n",
                report.iterations, report.initial_energy, report.final_energy);

    // The example doubles as a smoke test: the straight pose needs no
    // correction, the bend converges, and the correction reduces the error.
    bool ok = true;
    if (!(straightError < 1e-4)) {
        std::printf("FAIL: straight pose not volume preserving\n");
        ok = false;
    }
    if (!(report.accepted_energies.size() == report.iterations + 1)) {
        std::printf("FAIL: report energy history length\n");
        ok = false;
    }
    for (size_t i = 1; i < report.accepted_energies.size(); ++i) {
        if (report.accepted_energies[i] > report.accepted_energies[i - 1] + 1e-12) {
            std::printf("FAIL: energy increased at iteration %zu\n", i);
            ok = false;
        }
    }
    if (!(report.final_energy <= report.initial_energy + 1e-12)) {
        std::printf("FAIL: final energy exceeds initial energy\n");
        ok = false;
    }
    if (!(plainError > 1e-3)) {
        std::printf("FAIL: bend pose did not exhibit linear-blend compression\n");
        ok = false;
    }
    if (!(correctedError < plainError * 0.5)) {
        std::printf("FAIL: cage correction did not reduce volume error enough\n");
        ok = false;
    }
    if (!(std::fabs(corrected / restTotal - 1.0) < std::fabs(plain / restTotal - 1.0))) {
        std::printf("FAIL: total volume not closer to rest\n");
        ok = false;
    }
    std::printf("%s\n", ok ? "VOLUME_SKIN_EXAMPLE_OK" : "VOLUME_SKIN_EXAMPLE_FAILED");
    return ok ? 0 : 1;
}
