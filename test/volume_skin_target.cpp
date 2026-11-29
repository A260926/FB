// Tests for the optional tetrahedral-cage volume correction path.
//
// The scenarios use two asymmetric tetrahedra that share three vertices, a
// non-identity inverse bind pose, multi-bone weights, a sparse morph target
// and an animation-driven pose.  All expectations are recomputed here from the
// cage definition; the production entry point is exercised end to end.

#include <cal3d/volumeskin.h>

#include <cal3d/bone.h>
#include <cal3d/coreanimation.h>
#include <cal3d/corebone.h>
#include <cal3d/corekeyframe.h>
#include <cal3d/coremorphtarget.h>
#include <cal3d/coretrack.h>
#include <cal3d/coreskeleton.h>
#include <cal3d/coresubmesh.h>
#include <cal3d/matrix.h>
#include <cal3d/mixer.h>
#include <cal3d/quaternion.h>
#include <cal3d/skeleton.h>
#include <cal3d/submesh.h>
#include <cal3d/transform.h>
#include <cal3d/vector.h>
#include <cal3d/vector4.h>

#include "task_support/check.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <initializer_list>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

struct V3 {
    double x;
    double y;
    double z;

    V3() : x(0.0), y(0.0), z(0.0) {}
    V3(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}
    explicit V3(const CalVector& v) : x(v.x), y(v.y), z(v.z) {}
    explicit V3(const CalVector4& v) : x(v.x), y(v.y), z(v.z) {}
    explicit V3(const CalPoint4& v) : x(v.x), y(v.y), z(v.z) {}
};

V3 operator+(const V3& a, const V3& b) { return V3(a.x + b.x, a.y + b.y, a.z + b.z); }
V3 operator-(const V3& a, const V3& b) { return V3(a.x - b.x, a.y - b.y, a.z - b.z); }
V3 operator*(const V3& a, double s) { return V3(a.x * s, a.y * s, a.z * s); }
V3& operator+=(V3& a, const V3& b) { a.x += b.x; a.y += b.y; a.z += b.z; return a; }
V3 operator/(const V3& a, double s) { return V3(a.x / s, a.y / s, a.z / s); }
double dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(const V3& a, const V3& b) {
    return V3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
double norm(const V3& a) { return std::sqrt(dot(a, a)); }
double dist(const V3& a, const V3& b) { return norm(a - b); }

double tetraVolume(const V3& a, const V3& b, const V3& c, const V3& d) {
    return dot(b - a, cross(c - a, d - a)) / 6.0;
}

void tetraGradient(const V3 q[4], V3 g[4]) {
    const V3 u = q[1] - q[0];
    const V3 v = q[2] - q[0];
    const V3 w = q[3] - q[0];
    g[1] = cross(v, w) / 6.0;
    g[2] = cross(w, u) / 6.0;
    g[3] = cross(u, v) / 6.0;
    g[0] = V3() - (g[1] + g[2] + g[3]);
}

CalCoreSubmesh::InfluenceVector makeInfluences(
    std::initializer_list<std::pair<unsigned, float> > influences) {
    CalCoreSubmesh::InfluenceVector result;
    size_t i = 0;
    for (std::initializer_list<std::pair<unsigned, float> >::const_iterator it =
             influences.begin(); it != influences.end(); ++it, ++i) {
        const bool last = (i + 1 == influences.size());
        result.push_back(CalCoreSubmesh::Influence(it->first, it->second, last));
    }
    return result;
}

// Cage rest configuration: two asymmetric tetrahedra sharing {0,1,2}.
const CalVector kP0(0.0f, 0.0f, 0.0f);
const CalVector kP1(1.0f, 0.0f, 0.0f);
const CalVector kP2(0.0f, 1.0f, 0.0f);
const CalVector kP3(0.0f, 0.0f, 1.0f);
const CalVector kP4(0.3f, -0.2f, 1.7f);

const size_t kCellA = 0;
const size_t kCellB = 1;

CalVolumeCage makeCage() {
    CalVolumeCage cage;
    cage.rest.push_back(kP0);
    cage.rest.push_back(kP1);
    cage.rest.push_back(kP2);
    cage.rest.push_back(kP3);
    cage.rest.push_back(kP4);

    cage.weights.push_back(makeInfluences({ { 0u, 0.6f }, { 1u, 0.4f } }));
    cage.weights.push_back(makeInfluences({ { 0u, 0.2f }, { 1u, 0.5f }, { 2u, 0.3f } }));
    cage.weights.push_back(makeInfluences({ { 1u, 0.7f }, { 2u, 0.3f } }));
    cage.weights.push_back(makeInfluences({ { 0u, 0.3f }, { 2u, 0.7f } }));
    cage.weights.push_back(makeInfluences({ { 1u, 0.45f }, { 2u, 0.55f } }));

    cage.cells.push_back(std::array<size_t, 4>{ { 0, 1, 2, 3 } });
    cage.cells.push_back(std::array<size_t, 4>{ { 0, 1, 2, 4 } });
    return cage;
}

V3 barycentricPoint(const CalVolumeCage& cage, size_t cell, const std::array<double, 4>& b) {
    V3 p;
    for (int k = 0; k < 4; ++k) {
        p += V3(cage.rest[cage.cells[cell][k]]) * b[k];
    }
    return p;
}

struct SurfaceSpec {
    size_t cell;
    std::array<double, 4> bary;
    CalVector4 normal;
};

std::vector<SurfaceSpec> makeSurfaceSpecs(const CalVolumeCage& cage) {
    (void)cage;
    std::vector<SurfaceSpec> specs;
    specs.push_back({ kCellA, { { 1.0, 0.0, 0.0, 0.0 } }, CalVector4(0.0f, 0.0f, 1.0f, 0.0f) });
    specs.push_back({ kCellA, { { 0.0, 1.0, 0.0, 0.0 } }, CalVector4(0.0f, 0.0f, 1.0f, 0.0f) });
    specs.push_back({ kCellA, { { 0.0, 0.0, 1.0, 0.0 } }, CalVector4(0.0f, 0.0f, 1.0f, 0.0f) });
    // Midpoint on the 0-3 edge, duplicated to model a UV seam.
    specs.push_back({ kCellA, { { 0.5, 0.0, 0.0, 0.5 } }, CalVector4(0.0f, 0.0f, 1.0f, 0.0f) });
    specs.push_back({ kCellA, { { 0.5, 0.0, 0.0, 0.5 } }, CalVector4(0.0f, 0.0f, 1.0f, 0.0f) });
    // Inside the second tetrahedron, only referenced by a degenerate face.
    specs.push_back({ kCellB, { { 0.25, 0.25, 0.25, 0.25 } }, CalVector4(0.0f, 0.0f, 2.0f, 0.0f) });
    // Isolated vertex with a zero production normal.
    specs.push_back({ kCellB, { { 0.25, 0.25, 0.25, 0.25 } }, CalVector4(0.0f, 0.0f, 0.0f, 0.0f) });
    return specs;
}

CalCoreSubmesh::InfluenceVector surfaceInfluences(size_t index) {
    switch (index) {
        case 0: return makeInfluences({ { 0u, 1.0f } });
        case 1: return makeInfluences({ { 0u, 0.25f }, { 1u, 0.75f } });
        case 2: return makeInfluences({ { 1u, 1.0f } });
        case 3: return makeInfluences({ { 0u, 0.5f }, { 1u, 0.25f }, { 2u, 0.25f } });
        case 4: return makeInfluences({ { 1u, 0.6f }, { 2u, 0.4f } });
        case 5: return makeInfluences({ { 0u, 0.2f }, { 2u, 0.8f } });
        default: return makeInfluences({ { 0u, 0.4f }, { 1u, 0.4f }, { 2u, 0.2f } });
    }
}

const size_t kSurfaceVertexCount = 7;
const float kMorphWeight = 0.5f;
const CalPoint4 kMorphOffset(0.1f, 0.2f, 0.3f);

cal3d::RotateTranslate makeRestTransform(size_t bone) {
    CalQuaternion rotation;
    CalVector translation;
    switch (bone) {
        case 0:
            rotation = CalQuaternion();
            translation = CalVector(0.0f, 0.0f, 0.0f);
            break;
        case 1:
            rotation.setAxisAngle(CalVector(0.0f, 0.0f, 1.0f), 0.5f);
            translation = CalVector(0.3f, -0.2f, 0.1f);
            break;
        default:
            rotation.setAxisAngle(CalVector(1.0f, 0.0f, 0.0f), -0.4f);
            translation = CalVector(-0.2f, 0.4f, 0.3f);
            break;
    }
    return cal3d::RotateTranslate(rotation, translation);
}

std::shared_ptr<CalCoreSkeleton> makeCoreSkeleton(size_t boneCount) {
    std::shared_ptr<CalCoreSkeleton> core = std::make_shared<CalCoreSkeleton>();
    static const char* names[] = { "root", "joint", "tip" };
    for (size_t i = 0; i < boneCount; ++i) {
        std::shared_ptr<CalCoreBone> bone =
            std::make_shared<CalCoreBone>(names[i < 3 ? i : 0]);
        const cal3d::RotateTranslate rest = makeRestTransform(i);
        bone->relativeTransform = rest;
        bone->inverseBindPoseTransform = cal3d::invert(rest);
        core->addCoreBone(bone);
    }
    return core;
}

std::shared_ptr<CalCoreSubmesh> makeCoreMesh(const CalVolumeCage& cage) {
    const std::vector<SurfaceSpec> specs = makeSurfaceSpecs(cage);
    std::shared_ptr<CalCoreSubmesh> mesh = std::make_shared<CalCoreSubmesh>(
        static_cast<int>(specs.size()), false, 4);
    for (size_t i = 0; i < specs.size(); ++i) {
        const V3 p = barycentricPoint(cage, specs[i].cell, specs[i].bary);
        CalCoreSubmesh::Vertex vertex;
        vertex.position = CalPoint4(static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z));
        vertex.normal = specs[i].normal;
        mesh->addVertex(vertex, 0xffffffffu, surfaceInfluences(i));
    }
    mesh->addFace(CalCoreSubmesh::Face(0, 1, 2));
    mesh->addFace(CalCoreSubmesh::Face(0, 1, 3));
    mesh->addFace(CalCoreSubmesh::Face(0, 2, 4));
    // Degenerate triangle: contributes a zero area vector.
    mesh->addFace(CalCoreSubmesh::Face(5, 5, 5));

    CalCoreMorphTarget::VertexOffsetArray offsets;
    offsets.push_back(VertexOffset(1, kMorphOffset, CalVector4(0.0f, 0.0f, 0.0f, 0.0f)));
    mesh->addMorphTarget(std::make_shared<CalCoreMorphTarget>("bump", specs.size(), offsets));
    return mesh;
}

struct World {
    std::shared_ptr<CalCoreSkeleton> core;
    std::shared_ptr<CalCoreSubmesh> mesh;
    CalVolumeCage cage;
    CalVolumeBinding binding;
    std::string error;
};

World makeWorld(size_t boneCount = 3) {
    World world;
    world.core = makeCoreSkeleton(boneCount);
    world.cage = makeCage();
    const std::vector<SurfaceSpec> specs = makeSurfaceSpecs(world.cage);
    for (size_t i = 0; i < specs.size(); ++i) {
        world.cage.surface_cells.push_back(specs[i].cell);
        world.cage.barycentric.push_back(specs[i].bary);
    }
    world.mesh = makeCoreMesh(world.cage);
    return world;
}

bool bindWorld(World& world, const CalVolumeCage& cage) {
    return world.binding.bind(world.mesh, 3, cage, world.error);
}

std::unique_ptr<CalSkeleton> makeSkeleton(const World& world) {
    std::unique_ptr<CalSkeleton> skeleton = std::make_unique<CalSkeleton>(world.core);
    skeleton->calculateAbsolutePose();
    return skeleton;
}

std::unique_ptr<CalSubmesh> makeSubmesh(const World& world) {
    std::unique_ptr<CalSubmesh> submesh = std::make_unique<CalSubmesh>(world.mesh);
    submesh->setMorphTargetWeight("bump", kMorphWeight);
    return submesh;
}

// Independent linear blend skinning of a point.
V3 skinPoint(
    const CalSkeleton& skeleton,
    const CalCoreSubmesh::InfluenceVector& influences,
    const V3& rest) {
    double m[3][4] = { { 0.0, 0.0, 0.0, 0.0 }, { 0.0, 0.0, 0.0, 0.0 }, { 0.0, 0.0, 0.0, 0.0 } };
    for (size_t i = 0; i < influences.size(); ++i) {
        const CalCoreSubmesh::Influence& inf = influences[i];
        const BoneTransform& bt = skeleton.boneTransforms[inf.boneId];
        const double w = inf.weight;
        m[0][0] += w * bt.rowx.x;
        m[0][1] += w * bt.rowx.y;
        m[0][2] += w * bt.rowx.z;
        m[0][3] += w * bt.rowx.w;
        m[1][0] += w * bt.rowy.x;
        m[1][1] += w * bt.rowy.y;
        m[1][2] += w * bt.rowy.z;
        m[1][3] += w * bt.rowy.w;
        m[2][0] += w * bt.rowz.x;
        m[2][1] += w * bt.rowz.y;
        m[2][2] += w * bt.rowz.z;
        m[2][3] += w * bt.rowz.w;
    }
    return V3(
        m[0][0] * rest.x + m[0][1] * rest.y + m[0][2] * rest.z + m[0][3],
        m[1][0] * rest.x + m[1][1] * rest.y + m[1][2] * rest.z + m[1][3],
        m[2][0] * rest.x + m[2][1] * rest.y + m[2][2] * rest.z + m[2][3]);
}

V3 skinVector(
    const CalSkeleton& skeleton,
    const CalCoreSubmesh::InfluenceVector& influences,
    const V3& v) {
    double m[3][3] = { { 0.0, 0.0, 0.0 }, { 0.0, 0.0, 0.0 }, { 0.0, 0.0, 0.0 } };
    for (size_t i = 0; i < influences.size(); ++i) {
        const CalCoreSubmesh::Influence& inf = influences[i];
        const BoneTransform& bt = skeleton.boneTransforms[inf.boneId];
        const double w = inf.weight;
        m[0][0] += w * bt.rowx.x;
        m[0][1] += w * bt.rowx.y;
        m[0][2] += w * bt.rowx.z;
        m[1][0] += w * bt.rowy.x;
        m[1][1] += w * bt.rowy.y;
        m[1][2] += w * bt.rowy.z;
        m[2][0] += w * bt.rowz.x;
        m[2][1] += w * bt.rowz.y;
        m[2][2] += w * bt.rowz.z;
    }
    return V3(
        m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z,
        m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
        m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z);
}

std::vector<CalCoreSubmesh::InfluenceVector> splitInfluences(
    const CalCoreSubmesh& mesh,
    size_t vertexCount) {
    std::vector<CalCoreSubmesh::InfluenceVector> result(vertexCount);
    size_t vertex = 0;
    const CalCoreSubmesh::InfluenceVector& flat = mesh.getInfluences();
    for (size_t i = 0; i < flat.size() && vertex < vertexCount; ++i) {
        result[vertex].push_back(flat[i]);
        if (flat[i].lastInfluenceForThisVertex) {
            ++vertex;
        }
    }
    return result;
}

// Production position for a surface vertex: morph accumulation, then LBS.
V3 productionPosition(
    const World& world,
    const CalSubmesh& submesh,
    const CalSkeleton& skeleton,
    size_t vertex) {
    const std::vector<CalCoreSubmesh::InfluenceVector> influences =
        splitInfluences(*world.mesh, kSurfaceVertexCount);
    V3 base(world.mesh->getVectorVertex()[vertex].position);
    for (size_t m = 0; m < submesh.morphTargets.size(); ++m) {
        const cal3d::MorphTarget& target = submesh.morphTargets[m];
        if (target.weight == 0.0f) {
            continue;
        }
        const CalCoreMorphTarget::VertexOffsetArray& offsets =
            target.coreMorphTarget->vertexOffsets;
        for (size_t k = 0; k < offsets.size(); ++k) {
            if (offsets[k].vertexId == vertex) {
                base += V3(offsets[k].position) * target.weight;
            }
        }
    }
    return skinPoint(skeleton, influences[vertex], base);
}

V3 productionNormal(
    const World& world,
    const CalSubmesh& submesh,
    const CalSkeleton& skeleton,
    size_t vertex) {
    (void)submesh;
    const std::vector<CalCoreSubmesh::InfluenceVector> influences =
        splitInfluences(*world.mesh, kSurfaceVertexCount);
    const V3 base(world.mesh->getVectorVertex()[vertex].normal);
    return skinVector(skeleton, influences[vertex], base);
}

V3 cageY(
    const World& world,
    const CalSkeleton& skeleton,
    size_t point) {
    return skinPoint(skeleton, world.cage.weights[point], V3(world.cage.rest[point]));
}

std::vector<V3> allY(const World& world, const CalSkeleton& skeleton) {
    std::vector<V3> y(world.cage.rest.size());
    for (size_t i = 0; i < y.size(); ++i) {
        y[i] = cageY(world, skeleton, i);
    }
    return y;
}

double restVolumeOf(const World& world, size_t cell) {
    const std::array<size_t, 4>& c = world.cage.cells[cell];
    return tetraVolume(
        V3(world.cage.rest[c[0]]),
        V3(world.cage.rest[c[1]]),
        V3(world.cage.rest[c[2]]),
        V3(world.cage.rest[c[3]]));
}

double cageLengthScale(const World& world) {
    double maxEdge = 0.0;
    for (size_t t = 0; t < world.cage.cells.size(); ++t) {
        const std::array<size_t, 4>& c = world.cage.cells[t];
        for (int i = 0; i < 4; ++i) {
            for (int j = i + 1; j < 4; ++j) {
                maxEdge = std::max(maxEdge,
                    dist(V3(world.cage.rest[c[i]]), V3(world.cage.rest[c[j]])));
            }
        }
    }
    return maxEdge;
}

double energyAt(
    const World& world,
    const std::vector<V3>& x,
    const std::vector<V3>& y,
    double stiffness) {
    const double lengthScale = cageLengthScale(world);
    const double volumeWeight = stiffness * lengthScale * lengthScale;
    double energy = 0.0;
    for (size_t i = 0; i < x.size(); ++i) {
        const V3 d = x[i] - y[i];
        energy += 0.5 * dot(d, d);
    }
    for (size_t t = 0; t < world.cage.cells.size(); ++t) {
        const std::array<size_t, 4>& c = world.cage.cells[t];
        const double v = tetraVolume(x[c[0]], x[c[1]], x[c[2]], x[c[3]]);
        const double rest = restVolumeOf(world, t);
        const double r = v / rest - 1.0;
        energy += 0.5 * volumeWeight * r * r;
    }
    return energy;
}

void gradientAt(
    const World& world,
    const std::vector<V3>& x,
    const std::vector<V3>& y,
    double stiffness,
    const std::vector<bool>& pinned,
    std::vector<V3>& gradient) {
    const double lengthScale = cageLengthScale(world);
    const double volumeWeight = stiffness * lengthScale * lengthScale;
    gradient.assign(x.size(), V3());
    for (size_t i = 0; i < x.size(); ++i) {
        if (!pinned[i]) {
            gradient[i] = x[i] - y[i];
        }
    }
    for (size_t t = 0; t < world.cage.cells.size(); ++t) {
        const std::array<size_t, 4>& c = world.cage.cells[t];
        V3 q[4] = { x[c[0]], x[c[1]], x[c[2]], x[c[3]] };
        V3 g[4];
        tetraGradient(q, g);
        const double rest = restVolumeOf(world, t);
        const double v = tetraVolume(q[0], q[1], q[2], q[3]);
        const double coeff = volumeWeight * (v / rest - 1.0) / rest;
        for (int k = 0; k < 4; ++k) {
            if (!pinned[c[k]]) {
                gradient[c[k]] += g[k] * coeff;
            }
        }
    }
}

double freeGradientNorm(
    const std::vector<V3>& gradient,
    const std::vector<bool>& pinned) {
    double sum = 0.0;
    for (size_t i = 0; i < gradient.size(); ++i) {
        if (!pinned[i]) {
            sum += dot(gradient[i], gradient[i]);
        }
    }
    return std::sqrt(sum);
}

void setBoneTransform(
    CalSkeleton& skeleton,
    size_t bone,
    const cal3d::RotateTranslate& transform) {
    skeleton.boneTransforms[bone] = BoneTransform(
        CalMatrix(transform.rotation), transform.translation);
}

void applyPose(
    CalSkeleton& skeleton,
    const cal3d::RotateTranslate pose[3]) {
    for (size_t i = 0; i < 3; ++i) {
        setBoneTransform(skeleton, i, pose[i]);
    }
}

cal3d::RotateTranslate rotationPose(float ax, float ay, float az, float angle,
                                    const CalVector& translation) {
    CalVector axis(ax, ay, az);
    axis.normalize();
    CalQuaternion q;
    q.setAxisAngle(axis, angle);
    return cal3d::RotateTranslate(q, translation);
}

void makeBendPose(cal3d::RotateTranslate pose[3]) {
    pose[0] = rotationPose(0.0f, 0.0f, 1.0f, 0.7f, CalVector(0.10f, 0.05f, 0.02f));
    pose[1] = rotationPose(1.0f, 0.0f, 0.0f, -0.5f, CalVector(-0.05f, 0.10f, 0.15f));
    pose[2] = rotationPose(0.2f, 0.8f, 0.0f, 0.4f, CalVector(0.08f, -0.12f, 0.05f));
}

void makeOtherPose(cal3d::RotateTranslate pose[3]) {
    pose[0] = rotationPose(0.0f, 0.0f, 1.0f, -0.35f, CalVector(-0.02f, 0.03f, 0.07f));
    pose[1] = rotationPose(0.0f, 1.0f, 0.0f, 0.55f, CalVector(0.12f, -0.04f, 0.06f));
    pose[2] = rotationPose(1.0f, 0.0f, 0.0f, 0.7f, CalVector(-0.07f, 0.09f, -0.03f));
}

void applyReflection(CalSkeleton& skeleton) {
    for (size_t i = 0; i < 3; ++i) {
        skeleton.boneTransforms[i] = BoneTransform(
            CalVector4(-1.0f, 0.0f, 0.0f, 0.0f),
            CalVector4(0.0f, 1.0f, 0.0f, 0.0f),
            CalVector4(0.0f, 0.0f, 1.0f, 0.0f));
    }
}

void applyRigid(CalSkeleton& skeleton, const cal3d::RotateTranslate& rigid) {
    for (size_t i = 0; i < 3; ++i) {
        setBoneTransform(skeleton, i, rigid);
    }
}

// Exact floating-point rigid transform: 90-degree rotation about z plus a
// translation with binary-exact components.  Used where rigid covariance must
// hold to machine precision rather than to float-rotation tolerance.
void applyExactRigid(CalSkeleton& skeleton) {
    const BoneTransform bt(
        CalVector4(0.0f, -1.0f, 0.0f, 0.25f),
        CalVector4(1.0f, 0.0f, 0.0f, -0.5f),
        CalVector4(0.0f, 0.0f, 1.0f, 0.125f));
    for (size_t i = 0; i < 3; ++i) {
        skeleton.boneTransforms[i] = bt;
    }
}

V3 exactRigidPoint(const V3& p) {
    return V3(-p.y + 0.25, p.x - 0.5, p.z + 0.125);
}

std::vector<bool> pinnedMask(const CalVolumeCage& cage) {
    std::vector<bool> pinned(cage.rest.size(), false);
    for (size_t i = 0; i < cage.pinned.size(); ++i) {
        pinned[cage.pinned[i]] = true;
    }
    return pinned;
}

struct RunResult {
    bool ok;
    std::string error;
    CalVolumeReport report;
    std::vector<float> output;
};

RunResult runVolume(
    const World& world,
    const CalSkeleton& skeleton,
    const CalSubmesh& submesh,
    const CalVolumeOptions& options) {
    RunResult result;
    const size_t required = 8 * kSurfaceVertexCount;
    result.output.assign(required, -12345.0f);
    result.ok = CalPhysique::calculateVolumeVerticesAndNormals(
        skeleton, submesh, world.binding, options,
        result.output.data(), result.output.size(),
        result.report, result.error);
    return result;
}

// Same as runVolume, but with an independently constructed core mesh whose
// vertex order matches the binding's mesh.  Used to verify that mesh identity
// is checked by pointer rather than by geometry.
RunResult runVolumeOnMesh(
    const World& world,
    const std::shared_ptr<CalCoreSubmesh>& mesh,
    const CalSkeleton& skeleton,
    const CalVolumeOptions& options) {
    RunResult result;
    CalSubmesh submesh(mesh);
    submesh.setMorphTargetWeight("bump", kMorphWeight);
    const size_t required = 8 * kSurfaceVertexCount;
    result.output.assign(required, -12345.0f);
    result.ok = CalPhysique::calculateVolumeVerticesAndNormals(
        skeleton, submesh, world.binding, options,
        result.output.data(), result.output.size(),
        result.report, result.error);
    return result;
}

bool nearlyEqual(double a, double b, double tolerance) {
    return std::fabs(a - b) <= tolerance;
}

std::vector<V3> reportCagePositions(const CalVolumeReport& report) {
    std::vector<V3> positions(report.cage_positions.size());
    for (size_t i = 0; i < positions.size(); ++i) {
        positions[i] = V3(report.cage_positions[i]);
    }
    return positions;
}

V3 outputPosition(const std::vector<float>& output, size_t vertex) {
    return V3(output[8 * vertex + 0], output[8 * vertex + 1], output[8 * vertex + 2]);
}

V3 outputNormal(const std::vector<float>& output, size_t vertex) {
    return V3(output[8 * vertex + 4], output[8 * vertex + 5], output[8 * vertex + 6]);
}

std::vector<V3> expectedNormals(
    const World& world,
    const std::vector<V3>& positions,
    const std::vector<V3>& fallback) {
    std::vector<V3> accumulated(kSurfaceVertexCount);
    const CalCoreSubmesh::VectorFace& faces = world.mesh->getFaces();
    for (size_t f = 0; f < faces.size(); ++f) {
        const size_t i0 = faces[f].vertexId[0];
        const size_t i1 = faces[f].vertexId[1];
        const size_t i2 = faces[f].vertexId[2];
        const V3 area = cross(positions[i1] - positions[i0], positions[i2] - positions[i0]);
        accumulated[i0] += area;
        accumulated[i1] += area;
        accumulated[i2] += area;
    }
    std::vector<V3> normals(kSurfaceVertexCount);
    for (size_t i = 0; i < kSurfaceVertexCount; ++i) {
        V3 n = accumulated[i];
        double len = norm(n);
        if (!(len > 0.0) || !std::isfinite(len)) {
            n = fallback[i];
            len = norm(n);
        }
        if (len > 0.0 && std::isfinite(len)) {
            normals[i] = n * (1.0 / len);
        } else {
            normals[i] = V3();
        }
    }
    return normals;
}

bool checkFailureLeavesUntouched(
    const World& world,
    CalSkeleton& skeleton,
    CalSubmesh& submesh,
    const CalVolumeOptions& options) {
    const size_t required = 8 * kSurfaceVertexCount;
    std::vector<float> output(required);
    for (size_t i = 0; i < output.size(); ++i) {
        output[i] = 9876.5f + static_cast<float>(i);
    }
    CalVolumeReport report;
    report.initial_energy = 11.0;
    report.final_energy = 12.0;
    report.max_relative_volume_error = 13.0;
    report.iterations = 14;
    report.cage_positions.push_back(CalVector(42.0f, 43.0f, 44.0f));
    report.accepted_energies.push_back(15.0);
    std::string error;
    const bool ok = CalPhysique::calculateVolumeVerticesAndNormals(
        skeleton, submesh, world.binding, options,
        output.data(), output.size(), report, error);
    if (ok) {
        return false;
    }
    if (error.empty()) {
        return false;
    }
    for (size_t i = 0; i < output.size(); ++i) {
        if (output[i] != 9876.5f + static_cast<float>(i)) {
            return false;
        }
    }
    return report.initial_energy == 11.0
        && report.final_energy == 12.0
        && report.max_relative_volume_error == 13.0
        && report.iterations == 14
        && report.cage_positions.size() == 1
        && report.cage_positions[0].x == 42.0f
        && report.accepted_energies.size() == 1
        && report.accepted_energies[0] == 15.0;
}

// ---------------------------------------------------------------------------
// Cage validation cases
// ---------------------------------------------------------------------------

int caseCageValidBind() {
    World world = makeWorld();
    TASK_CHECK(bindWorld(world, world.cage));
    TASK_CHECK(world.binding.isBound());
    TASK_CHECK(world.error.empty());

    // A fresh world with a mismatched bone count must fail.
    World wrongBones = makeWorld(3);
    std::string error;
    TASK_CHECK(!wrongBones.binding.bind(wrongBones.mesh, 0, wrongBones.cage, error));
    TASK_CHECK(!error.empty());

    TASK_CHECK(!world.binding.bind(nullptr, 3, world.cage, error));
    TASK_CHECK(!error.empty());
    return 0;
}

int caseCageRejectsData() {
    World reference = makeWorld();
    std::string error;

    // Non-finite rest point.
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.rest[0].x = std::numeric_limits<float>::quiet_NaN();
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    // Non-finite and negative weights, bad sums, out-of-range bone ids and a
    // misplaced last-influence flag.
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.weights[0][0].weight = std::numeric_limits<float>::quiet_NaN();
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.weights[1][0].weight = -0.1f;
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.weights[2][0].weight = 0.2f; // sum below one
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.weights[3][1].boneId = 3; // out of range for bone_count 3
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.weights[4][0].lastInfluenceForThisVertex = 1;
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.weights[4].back().lastInfluenceForThisVertex = 0;
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    // Degenerate and inverted tetrahedra.
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.cells[0] = std::array<size_t, 4>{ { 0, 0, 2, 3 } };
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.cells[1] = std::array<size_t, 4>{ { 0, 1, 4, 2 } };
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.rest[4] = CalVector(0.3f, -0.2f, 0.0f); // coplanar with cell A base
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    // Bad embedding.
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.barycentric[0][0] = 2.0;
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.barycentric[1][1] = 0.5;
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.barycentric[2] = std::array<double, 4>{ { 0.0, 0.0, 0.0, 1.0 } };
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.surface_cells.pop_back();
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.surface_cells[0] = 99;
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    // Invalid pins.
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.pinned.push_back(0);
        cage.pinned.push_back(0);
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.pinned.push_back(5);
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    // Structural problems.
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.rest.clear();
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.weights.pop_back();
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    {
        World world = makeWorld();
        CalVolumeCage cage = world.cage;
        cage.cells.clear();
        cage.surface_cells.assign(kSurfaceVertexCount, 0);
        cage.barycentric.assign(kSurfaceVertexCount, std::array<double, 4>{ { 1, 0, 0, 0 } });
        TASK_CHECK(!world.binding.bind(world.mesh, 3, cage, error));
    }
    return 0;
}

int caseCageBindAtomicAndCopies() {
    World world = makeWorld();
    TASK_CHECK(bindWorld(world, world.cage));

    CalSkeleton skeleton = *makeSkeleton(world);
    applyRigid(skeleton, rotationPose(0.0f, 0.0f, 1.0f, 0.3f, CalVector(0.1f, 0.0f, 0.0f)));
    CalSubmesh submesh = *makeSubmesh(world);
    CalVolumeOptions options;
    RunResult before = runVolume(world, skeleton, submesh, options);
    TASK_CHECK(before.ok);

    // A failed rebind must leave the old binding usable.
    CalVolumeCage invalid = world.cage;
    invalid.rest[3].z = 0.0f;
    std::string error;
    TASK_CHECK(!world.binding.bind(world.mesh, 3, invalid, error));
    TASK_CHECK(!error.empty());
    TASK_CHECK(world.binding.isBound());
    RunResult afterFailure = runVolume(world, skeleton, submesh, options);
    TASK_CHECK(afterFailure.ok);
    TASK_CHECK(afterFailure.output == before.output);
    TASK_CHECK(afterFailure.report.final_energy == before.report.final_energy);

    // The binding owns a copy of the cage: mutating the caller's cage after a
    // successful bind must not change results.
    world.cage.rest[0] = CalVector(9.0f, 9.0f, 9.0f);
    world.cage.weights[0][0].weight = 1.0f;
    RunResult afterMutation = runVolume(world, skeleton, submesh, options);
    TASK_CHECK(afterMutation.ok);
    TASK_CHECK(afterMutation.output == before.output);
    return 0;
}

// ---------------------------------------------------------------------------
// Solver cases
// ---------------------------------------------------------------------------

int caseSolverRigidCovariance() {
    World world = makeWorld();
    TASK_CHECK(bindWorld(world, world.cage));
    CalSkeleton skeleton = *makeSkeleton(world);
    CalSubmesh submesh = *makeSubmesh(world);

    applyExactRigid(skeleton);

    CalVolumeOptions options;
    RunResult result = runVolume(world, skeleton, submesh, options);
    TASK_CHECK(result.ok);
    TASK_CHECK(result.report.initial_energy >= 0.0);
    TASK_CHECK(result.report.initial_energy < 1e-10);
    TASK_CHECK(result.report.final_energy < 1e-10);
    TASK_CHECK(result.report.iterations <= 2);
    TASK_CHECK(result.report.accepted_energies.size() == result.report.iterations + 1);
    TASK_CHECK(result.report.cage_positions.size() == world.cage.rest.size());

    const std::vector<V3> y = allY(world, skeleton);
    for (size_t i = 0; i < y.size(); ++i) {
        const V3 expected = exactRigidPoint(V3(world.cage.rest[i]));
        TASK_CHECK(dist(y[i], expected) < 1e-6);
        const V3 published(result.report.cage_positions[i]);
        TASK_CHECK(dist(published, y[i]) < 1e-6);
    }
    // Published float cage positions have float-sized volume error, but the
    // independent double check is essentially exact.
    const std::vector<V3> x = reportCagePositions(result.report);
    for (size_t t = 0; t < world.cage.cells.size(); ++t) {
        const std::array<size_t, 4>& c = world.cage.cells[t];
        const double v = tetraVolume(
            V3(world.cage.rest[c[0]]),
            V3(world.cage.rest[c[1]]),
            V3(world.cage.rest[c[2]]),
            V3(world.cage.rest[c[3]]));
        const double publishedV = tetraVolume(x[c[0]], x[c[1]], x[c[2]], x[c[3]]);
        TASK_CHECK(std::fabs(publishedV / v - 1.0) < 1e-6);
    }
    return 0;
}

int caseSolverPinnedPoints() {
    World world = makeWorld();
    world.cage.pinned.push_back(1);
    world.cage.pinned.push_back(3);
    TASK_CHECK(bindWorld(world, world.cage));
    CalSkeleton skeleton = *makeSkeleton(world);
    CalSubmesh submesh = *makeSubmesh(world);

    cal3d::RotateTranslate pose[3];
    makeBendPose(pose);
    applyPose(skeleton, pose);

    CalVolumeOptions options;
    options.tolerance = 1e-9;
    RunResult result = runVolume(world, skeleton, submesh, options);
    TASK_CHECK(result.ok);
    TASK_CHECK(result.report.iterations >= 1);
    TASK_CHECK(result.report.accepted_energies.size() == result.report.iterations + 1);

    const std::vector<V3> y = allY(world, skeleton);
    const std::vector<V3> x = reportCagePositions(result.report);
    for (size_t i = 0; i < world.cage.pinned.size(); ++i) {
        const size_t p = world.cage.pinned[i];
        TASK_CHECK(dist(x[p], y[p]) < 1e-6);
    }
    // At least one free point must have moved to reduce the volume error.
    bool moved = false;
    for (size_t i = 0; i < x.size(); ++i) {
        if (!std::binary_search(world.cage.pinned.begin(), world.cage.pinned.end(), i)
            && dist(x[i], y[i]) > 1e-5) {
            moved = true;
        }
    }
    TASK_CHECK(moved);

    // Free-gradient at the published configuration, checked independently.
    std::vector<bool> pinned = pinnedMask(world.cage);
    std::vector<V3> gradient;
    gradientAt(world, x, y, options.stiffness, pinned, gradient);
    const double scale = std::max(cageLengthScale(world), std::sqrt(dot(y[0], y[0]) + 1.0));
    TASK_CHECK(freeGradientNorm(gradient, pinned) <= 1e-3 * scale);
    return 0;
}

int caseSolverZeroStiffness() {
    World world = makeWorld();
    TASK_CHECK(bindWorld(world, world.cage));
    CalSkeleton skeleton = *makeSkeleton(world);
    CalSubmesh submesh = *makeSubmesh(world);

    cal3d::RotateTranslate pose[3];
    makeBendPose(pose);
    applyPose(skeleton, pose);

    CalVolumeOptions options;
    options.stiffness = 0.0;
    RunResult result = runVolume(world, skeleton, submesh, options);
    TASK_CHECK(result.ok);
    TASK_CHECK(result.report.iterations == 0);
    TASK_CHECK(result.report.accepted_energies.size() == 1);
    TASK_CHECK(std::fabs(result.report.initial_energy) < 1e-12);
    TASK_CHECK(std::fabs(result.report.final_energy) < 1e-12);

    const std::vector<V3> y = allY(world, skeleton);
    const std::vector<V3> x = reportCagePositions(result.report);
    TASK_CHECK(x.size() == y.size());
    for (size_t i = 0; i < y.size(); ++i) {
        TASK_CHECK(dist(x[i], y[i]) < 1e-6);
    }
    // The output surface must still be the production skin (no correction).
    for (size_t v = 0; v < kSurfaceVertexCount; ++v) {
        const V3 expected = productionPosition(world, submesh, skeleton, v);
        TASK_CHECK(dist(outputPosition(result.output, v), expected) < 1e-5);
    }
    return 0;
}

int caseSolverRejectsInitialInversion() {
    World world = makeWorld();
    TASK_CHECK(bindWorld(world, world.cage));
    CalSkeleton skeleton = *makeSkeleton(world);
    CalSubmesh submesh = *makeSubmesh(world);
    applyReflection(skeleton);

    CalVolumeOptions options;
    TASK_CHECK(checkFailureLeavesUntouched(world, skeleton, submesh, options));

    // Even with zero stiffness the initial configuration is rejected.
    options.stiffness = 0.0;
    TASK_CHECK(checkFailureLeavesUntouched(world, skeleton, submesh, options));
    return 0;
}

int caseSolverBudgetRollback() {
    World world = makeWorld();
    TASK_CHECK(bindWorld(world, world.cage));
    CalSkeleton skeleton = *makeSkeleton(world);
    CalSubmesh submesh = *makeSubmesh(world);

    // Uniform shear preserves volume, so only the per-bone variation matters.
    // Give the bones different scales along one axis: this changes cell
    // volumes without inverting them and needs more than one Newton step.
    const BoneTransform transforms[3] = {
        BoneTransform(CalVector4(1.0f, 0.0f, 0.0f, 0.0f),
                      CalVector4(0.0f, 1.0f, 0.0f, 0.0f),
                      CalVector4(0.0f, 0.0f, 1.0f, 0.0f)),
        BoneTransform(CalVector4(1.3f, 0.0f, 0.0f, 0.0f),
                      CalVector4(0.0f, 1.0f, 0.0f, 0.0f),
                      CalVector4(0.0f, 0.0f, 1.0f, 0.0f)),
        BoneTransform(CalVector4(0.8f, 0.0f, 0.0f, 0.0f),
                      CalVector4(0.0f, 1.0f, 0.0f, 0.0f),
                      CalVector4(0.0f, 0.0f, 1.0f, 0.0f)),
    };
    for (size_t i = 0; i < 3; ++i) {
        skeleton.boneTransforms[i] = transforms[i];
    }

    CalVolumeOptions options;
    options.tolerance = 1e-13;
    options.max_iterations = 1;
    TASK_CHECK(checkFailureLeavesUntouched(world, skeleton, submesh, options));
    return 0;
}

int caseSolverConvergesAndReports() {
    World world = makeWorld();
    TASK_CHECK(bindWorld(world, world.cage));
    CalSkeleton skeleton = *makeSkeleton(world);
    CalSubmesh submesh = *makeSubmesh(world);

    applyRigid(skeleton, rotationPose(0.0f, 0.0f, 1.0f, 0.35f, CalVector(0.05f, 0.02f, -0.03f)));

    CalVolumeOptions options;
    options.stiffness = 10.0;
    options.tolerance = 1e-9;
    options.max_iterations = 200;
    RunResult result = runVolume(world, skeleton, submesh, options);
    TASK_CHECK(result.ok);
    TASK_CHECK(result.report.iterations >= 1);
    TASK_CHECK(result.report.iterations <= options.max_iterations);

    const std::vector<V3> y = allY(world, skeleton);
    // Independent initial energy: at x == y the data term vanishes.
    const double independentInitial = energyAt(world, y, y, options.stiffness);
    TASK_CHECK(nearlyEqual(result.report.initial_energy, independentInitial, 1e-9 * std::max(1.0, independentInitial)));

    const std::vector<V3> x = reportCagePositions(result.report);
    const double independentFinal = energyAt(world, x, y, options.stiffness);
    TASK_CHECK(nearlyEqual(result.report.final_energy, independentFinal, 1e-5 * std::max(1.0, independentFinal)));
    TASK_CHECK(result.report.accepted_energies.size() == result.report.iterations + 1);
    TASK_CHECK(nearlyEqual(result.report.accepted_energies.front(), result.report.initial_energy, 1e-9));
    for (size_t i = 1; i < result.report.accepted_energies.size(); ++i) {
        TASK_CHECK(result.report.accepted_energies[i] <= result.report.accepted_energies[i - 1] + 1e-9);
    }
    TASK_CHECK(result.report.final_energy <= result.report.initial_energy + 1e-9);

    // Independent volume error from the published cage positions.
    double maxRelativeError = 0.0;
    for (size_t t = 0; t < world.cage.cells.size(); ++t) {
        const std::array<size_t, 4>& c = world.cage.cells[t];
        const double v = tetraVolume(x[c[0]], x[c[1]], x[c[2]], x[c[3]]);
        const double rel = std::fabs(v / restVolumeOf(world, t) - 1.0);
        if (rel > maxRelativeError) {
            maxRelativeError = rel;
        }
    }
    TASK_CHECK(nearlyEqual(result.report.max_relative_volume_error, maxRelativeError, 1e-6));
    TASK_CHECK(result.report.max_relative_volume_error < 1e-3);

    // The corrected configuration must be closer to the rest volume than the
    // raw skinning was.
    double initialRelativeError = 0.0;
    for (size_t t = 0; t < world.cage.cells.size(); ++t) {
        const std::array<size_t, 4>& c = world.cage.cells[t];
        const double v = tetraVolume(y[c[0]], y[c[1]], y[c[2]], y[c[3]]);
        initialRelativeError = std::max(initialRelativeError,
            std::fabs(v / restVolumeOf(world, t) - 1.0));
    }
    TASK_CHECK(maxRelativeError < initialRelativeError);

    // Stationarity checked by an independently computed gradient.
    std::vector<bool> pinned = pinnedMask(world.cage);
    std::vector<V3> gradient;
    gradientAt(world, x, y, options.stiffness, pinned, gradient);
    double yNormSquared = 0.0;
    for (size_t i = 0; i < y.size(); ++i) {
        yNormSquared += dot(y[i], y[i]);
    }
    const double scale = std::max(cageLengthScale(world), std::sqrt(yNormSquared));
    TASK_CHECK(freeGradientNorm(gradient, pinned) <= 1e-3 * scale);
    return 0;
}

int caseSolverFiniteDifferenceGradient() {
    World world = makeWorld();
    TASK_CHECK(bindWorld(world, world.cage));
    CalSkeleton skeleton = *makeSkeleton(world);

    cal3d::RotateTranslate pose[3];
    makeBendPose(pose);
    applyPose(skeleton, pose);
    const std::vector<V3> y = allY(world, skeleton);

    // A deterministic perturbation away from y.
    std::vector<V3> x = y;
    for (size_t i = 0; i < x.size(); ++i) {
        x[i] += V3(0.03 * std::sin(1.0 + 2.0 * static_cast<double>(i)),
                   0.02 * std::cos(0.5 + 1.7 * static_cast<double>(i)),
                   -0.025 * std::sin(0.3 + static_cast<double>(i)));
    }

    const double stiffness = 7.5;
    std::vector<bool> pinned(world.cage.rest.size(), false);
    std::vector<V3> analytic;
    gradientAt(world, x, y, stiffness, pinned, analytic);

    const double h = 1e-6 * cageLengthScale(world);
    for (size_t i = 0; i < x.size(); ++i) {
        for (int axis = 0; axis < 3; ++axis) {
            std::vector<V3> plus = x;
            std::vector<V3> minus = x;
            if (axis == 0) {
                plus[i].x += h;
                minus[i].x -= h;
            } else if (axis == 1) {
                plus[i].y += h;
                minus[i].y -= h;
            } else {
                plus[i].z += h;
                minus[i].z -= h;
            }
            const double fd = (energyAt(world, plus, y, stiffness)
                             - energyAt(world, minus, y, stiffness)) / (2.0 * h);
            const double a = axis == 0 ? analytic[i].x : (axis == 1 ? analytic[i].y : analytic[i].z);
            TASK_CHECK(std::fabs(fd - a) <= 1e-4 * std::max(1.0, std::fabs(a)));
        }
    }
    return 0;
}

int caseSolverInvalidOptions() {
    World world = makeWorld();
    TASK_CHECK(bindWorld(world, world.cage));
    CalSkeleton skeleton = *makeSkeleton(world);
    CalSubmesh submesh = *makeSubmesh(world);
    cal3d::RotateTranslate pose[3];
    makeBendPose(pose);
    applyPose(skeleton, pose);

    CalVolumeOptions options;
    options.stiffness = -1.0;
    TASK_CHECK(checkFailureLeavesUntouched(world, skeleton, submesh, options));

    options = CalVolumeOptions();
    options.tolerance = 0.0;
    TASK_CHECK(checkFailureLeavesUntouched(world, skeleton, submesh, options));

    options = CalVolumeOptions();
    options.max_iterations = 0;
    TASK_CHECK(checkFailureLeavesUntouched(world, skeleton, submesh, options));

    // Output capacity and a null buffer.
    const size_t required = 8 * kSurfaceVertexCount;
    {
        std::vector<float> output(required, 7.0f);
        CalVolumeReport report;
        report.iterations = 3;
        std::string error;
        options = CalVolumeOptions();
        TASK_CHECK(!CalPhysique::calculateVolumeVerticesAndNormals(
            skeleton, submesh, world.binding, options,
            output.data(), required - 1, report, error));
        TASK_CHECK(report.iterations == 3);
        for (size_t i = 0; i < output.size(); ++i) {
            TASK_CHECK(output[i] == 7.0f);
        }
    }
    {
        CalVolumeReport report;
        report.iterations = 5;
        report.final_energy = 9.0;
        std::string error;
        options = CalVolumeOptions();
        TASK_CHECK(!CalPhysique::calculateVolumeVerticesAndNormals(
            skeleton, submesh, world.binding, options,
            static_cast<float*>(nullptr), required, report, error));
        TASK_CHECK(report.iterations == 5);
        TASK_CHECK(report.final_energy == 9.0);
        TASK_CHECK(!error.empty());
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Pipeline cases
// ---------------------------------------------------------------------------

int casePipelineRigidFullSurface() {
    World world = makeWorld();
    TASK_CHECK(bindWorld(world, world.cage));
    CalSkeleton skeleton = *makeSkeleton(world);
    CalSubmesh submesh = *makeSubmesh(world);

    const cal3d::RotateTranslate rigid =
        rotationPose(0.3f, 0.4f, 0.5f, 0.8f, CalVector(-0.1f, 0.25f, 0.05f));
    applyRigid(skeleton, rigid);

    CalVolumeOptions options;
    RunResult result = runVolume(world, skeleton, submesh, options);
    TASK_CHECK(result.ok);

    std::vector<V3> expectedPositions(kSurfaceVertexCount);
    std::vector<V3> fallbackNormals(kSurfaceVertexCount);
    for (size_t v = 0; v < kSurfaceVertexCount; ++v) {
        expectedPositions[v] = productionPosition(world, submesh, skeleton, v);
        fallbackNormals[v] = productionNormal(world, submesh, skeleton, v);
        TASK_CHECK(dist(outputPosition(result.output, v), expectedPositions[v]) < 1e-5);
    }
    const std::vector<V3> expectedN = expectedNormals(world, expectedPositions, fallbackNormals);
    for (size_t v = 0; v < kSurfaceVertexCount; ++v) {
        TASK_CHECK(dist(outputNormal(result.output, v), expectedN[v]) < 1e-5);
        TASK_CHECK(result.output[8 * v + 3] == 1.0f);
        TASK_CHECK(result.output[8 * v + 7] == 0.0f);
    }
    // Isolated vertex with zero production normal stays zero.
    TASK_CHECK(norm(outputNormal(result.output, 6)) == 0.0);
    return 0;
}

int casePipelineBendSurfaceAndNormals() {
    World world = makeWorld();
    TASK_CHECK(bindWorld(world, world.cage));
    CalSkeleton skeleton = *makeSkeleton(world);
    CalSubmesh submesh = *makeSubmesh(world);

    // A rotation applied to every bone is a valid, volume-preserving "bend".
    applyRigid(skeleton, rotationPose(0.25f, 0.55f, 0.1f, 0.6f, CalVector(0.04f, -0.02f, 0.07f)));

    CalVolumeOptions options;
    options.tolerance = 1e-9;
    RunResult result = runVolume(world, skeleton, submesh, options);
    TASK_CHECK(result.ok);

    const std::vector<V3> y = allY(world, skeleton);
    const std::vector<V3> x = reportCagePositions(result.report);
    TASK_CHECK(x.size() == y.size());

    std::vector<V3> expectedPositions(kSurfaceVertexCount);
    std::vector<V3> fallbackNormals(kSurfaceVertexCount);
    for (size_t v = 0; v < kSurfaceVertexCount; ++v) {
        const V3 production = productionPosition(world, submesh, skeleton, v);
        const size_t cell = world.cage.surface_cells[v];
        const std::array<double, 4>& b = world.cage.barycentric[v];
        V3 displacement;
        for (int k = 0; k < 4; ++k) {
            const size_t corner = world.cage.cells[cell][k];
            displacement += (x[corner] - y[corner]) * b[k];
        }
        expectedPositions[v] = production + displacement;
        fallbackNormals[v] = productionNormal(world, submesh, skeleton, v);
        TASK_CHECK(dist(outputPosition(result.output, v), expectedPositions[v]) < 2e-5);
    }

    const std::vector<V3> expectedN = expectedNormals(world, expectedPositions, fallbackNormals);
    for (size_t v = 0; v < kSurfaceVertexCount; ++v) {
        TASK_CHECK(dist(outputNormal(result.output, v), expectedN[v]) < 2e-5);
    }

    // The duplicated seam vertices are accumulated separately.
    const V3 n3 = outputNormal(result.output, 3);
    const V3 n4 = outputNormal(result.output, 4);
    TASK_CHECK(norm(n3) > 0.5);
    TASK_CHECK(norm(n4) > 0.5);
    TASK_CHECK(dist(n3, n4) > 1e-4);

    // Degenerate-face vertex falls back to the normalized production normal.
    const V3 production5 = productionNormal(world, submesh, skeleton, 5);
    const V3 expected5 = production5 * (1.0 / norm(production5));
    TASK_CHECK(dist(outputNormal(result.output, 5), expected5) < 2e-5);
    // Isolated zero-normal vertex remains zero.
    TASK_CHECK(norm(outputNormal(result.output, 6)) == 0.0);
    return 0;
}

int casePipelineMorphMultiBone() {
    World world = makeWorld();
    TASK_CHECK(bindWorld(world, world.cage));
    CalSkeleton skeleton = *makeSkeleton(world);
    CalSubmesh submesh = *makeSubmesh(world);

    // The sparse morph shifts only vertex 1, on top of its multi-bone LBS.
    const V3 expectedShift = V3(kMorphOffset) * kMorphWeight;
    const V3 morphedRest = productionPosition(world, submesh, skeleton, 1);
    const V3 baseRest = skinPoint(
        skeleton,
        splitInfluences(*world.mesh, kSurfaceVertexCount)[1],
        V3(world.mesh->getVectorVertex()[1].position));
    TASK_CHECK(dist(morphedRest, baseRest + expectedShift) < 1e-5);
    // The morph is sparse: other vertices do not move at the bind pose.
    const V3 vertex0Morphed = productionPosition(world, submesh, skeleton, 0);
    const V3 vertex0Base = skinPoint(
        skeleton,
        splitInfluences(*world.mesh, kSurfaceVertexCount)[0],
        V3(world.mesh->getVectorVertex()[0].position));
    TASK_CHECK(dist(vertex0Morphed, vertex0Base) < 1e-6);

    // With a volume-preserving pose the corrected positions are exactly the
    // production positions (morph included) plus the cage displacement.
    applyRigid(skeleton, rotationPose(0.0f, 0.4f, 0.9f, 0.45f, CalVector(-0.03f, 0.08f, 0.02f)));
    CalVolumeOptions options;
    options.tolerance = 1e-9;
    RunResult result = runVolume(world, skeleton, submesh, options);
    TASK_CHECK(result.ok);
    const std::vector<V3> y = allY(world, skeleton);
    const std::vector<V3> x = reportCagePositions(result.report);
    for (size_t v = 0; v < kSurfaceVertexCount; ++v) {
        const V3 production = productionPosition(world, submesh, skeleton, v);
        const size_t cell = world.cage.surface_cells[v];
        V3 displacement;
        for (int k = 0; k < 4; ++k) {
            const size_t corner = world.cage.cells[cell][k];
            displacement += (x[corner] - y[corner]) * world.cage.barycentric[v][k];
        }
        TASK_CHECK(dist(outputPosition(result.output, v), production + displacement) < 2e-5);
    }
    return 0;
}

int casePipelineRepeatedAndReversed() {
    World world = makeWorld();
    TASK_CHECK(bindWorld(world, world.cage));
    CalSkeleton skeletonA = *makeSkeleton(world);
    CalSkeleton skeletonB = *makeSkeleton(world);
    CalSubmesh submeshA = *makeSubmesh(world);
    CalSubmesh submeshB = *makeSubmesh(world);

    cal3d::RotateTranslate poseA[3];
    cal3d::RotateTranslate poseB[3];
    makeBendPose(poseA);
    makeOtherPose(poseB);

    CalVolumeOptions options;
    options.tolerance = 1e-9;

    applyPose(skeletonA, poseA);
    RunResult a1 = runVolume(world, skeletonA, submeshA, options);
    TASK_CHECK(a1.ok);
    applyPose(skeletonB, poseB);
    RunResult b1 = runVolume(world, skeletonB, submeshB, options);
    TASK_CHECK(b1.ok);
    applyPose(skeletonA, poseA);
    RunResult a2 = runVolume(world, skeletonA, submeshA, options);
    TASK_CHECK(a2.ok);
    // Repeated query and interleaved characters sharing one binding.
    TASK_CHECK(a1.output == a2.output);
    TASK_CHECK(a1.report.final_energy == a2.report.final_energy);
    TASK_CHECK(a1.report.iterations == a2.report.iterations);

    // Reversed order on the same objects gives the same per-pose results.
    applyPose(skeletonA, poseB);
    RunResult b2 = runVolume(world, skeletonA, submeshA, options);
    TASK_CHECK(b2.ok);
    TASK_CHECK(b2.output == b1.output);
    TASK_CHECK(b2.report.final_energy == b1.report.final_energy);

    applyPose(skeletonA, poseA);
    RunResult a3 = runVolume(world, skeletonA, submeshA, options);
    TASK_CHECK(a3.ok);
    TASK_CHECK(a3.output == a1.output);
    TASK_CHECK(a3.report.final_energy == a1.report.final_energy);
    return 0;
}

int casePipelineRuntimeFailures() {
    World world = makeWorld();
    TASK_CHECK(bindWorld(world, world.cage));
    CalSkeleton skeleton = *makeSkeleton(world);
    CalSubmesh submesh = *makeSubmesh(world);

    cal3d::RotateTranslate pose[3];
    makeBendPose(pose);
    applyPose(skeleton, pose);
    CalVolumeOptions options;

    // A different core mesh with deliberately mismatched topology.
    {
        std::shared_ptr<CalCoreSubmesh> other = std::make_shared<CalCoreSubmesh>(2, false, 1);
        for (int i = 0; i < 2; ++i) {
            CalCoreSubmesh::Vertex v;
            v.position = CalPoint4(static_cast<float>(i), 0.0f, 0.0f);
            v.normal = CalVector4(0.0f, 0.0f, 1.0f, 0.0f);
            other->addVertex(v, 0xffffffffu, makeInfluences({ { 0u, 1.0f } }));
        }
        other->addFace(CalCoreSubmesh::Face(0, 1, 0));
        RunResult mismatched = runVolumeOnMesh(world, other, skeleton, options);
        TASK_CHECK(!mismatched.ok);
        TASK_CHECK(!mismatched.error.empty());
        for (size_t i = 0; i < mismatched.output.size(); ++i) {
            TASK_CHECK(mismatched.output[i] == -12345.0f);
        }
        TASK_CHECK(mismatched.report.iterations == 0);
        TASK_CHECK(mismatched.report.accepted_energies.empty());
    }

    // Same properties but a different CalCoreSubmesh instance: rejected.
    {
        CalVolumeCage copyCage = makeCage();
        std::shared_ptr<CalCoreSubmesh> cloneMesh = makeCoreMesh(copyCage);
        TASK_CHECK(cloneMesh->getVertexCount() == world.mesh->getVertexCount());
        TASK_CHECK(cloneMesh.get() != world.mesh.get());
        RunResult clone = runVolumeOnMesh(world, cloneMesh, skeleton, options);
        TASK_CHECK(!clone.ok);
        TASK_CHECK(!clone.error.empty());
        TASK_CHECK(clone.report.iterations == 0);
        for (size_t i = 0; i < clone.output.size(); ++i) {
            TASK_CHECK(clone.output[i] == -12345.0f);
        }
    }

    // Too few bones in the skeleton.
    {
        World small = makeWorld(2);
        TASK_CHECK(bindWorld(small, small.cage));
        CalSkeleton smallSkeleton = *makeSkeleton(small);
        CalSubmesh smallSubmesh = *makeSubmesh(small);
        RunResult smallResult;
        smallResult.output.assign(8 * kSurfaceVertexCount, 4.0f);
        CalVolumeReport smallReport;
        std::string error;
        options = CalVolumeOptions();
        TASK_CHECK(!CalPhysique::calculateVolumeVerticesAndNormals(
            smallSkeleton, smallSubmesh, small.binding, options,
            smallResult.output.data(), smallResult.output.size(), smallReport, error));
        TASK_CHECK(!error.empty());
        for (size_t i = 0; i < smallResult.output.size(); ++i) {
            TASK_CHECK(smallResult.output[i] == 4.0f);
        }
        TASK_CHECK(smallReport.iterations == 0);
    }

    // Unbound binding.
    {
        World unbound = makeWorld();
        CalSkeleton unboundSkeleton = *makeSkeleton(unbound);
        CalSubmesh unboundSubmesh = *makeSubmesh(unbound);
        std::string error;
        std::vector<float> output(8 * kSurfaceVertexCount, 5.0f);
        CalVolumeReport report;
        options = CalVolumeOptions();
        TASK_CHECK(!CalPhysique::calculateVolumeVerticesAndNormals(
            unboundSkeleton, unboundSubmesh, unbound.binding, options,
            output.data(), output.size(), report, error));
        TASK_CHECK(!error.empty());
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Registration
// ---------------------------------------------------------------------------

} // namespace

const struct task_case task_cases[] = {
    { "cage", "cage_valid_bind", caseCageValidBind },
    { "cage", "cage_rejects_data", caseCageRejectsData },
    { "cage", "cage_bind_atomic_and_copies", caseCageBindAtomicAndCopies },
    { "solver", "solver_rigid_covariance", caseSolverRigidCovariance },
    { "solver", "solver_pinned_points", caseSolverPinnedPoints },
    { "solver", "solver_zero_stiffness", caseSolverZeroStiffness },
    { "solver", "solver_rejects_initial_inversion", caseSolverRejectsInitialInversion },
    { "solver", "solver_budget_rollback", caseSolverBudgetRollback },
    { "solver", "solver_converges_and_reports", caseSolverConvergesAndReports },
    { "solver", "solver_finite_difference_gradient", caseSolverFiniteDifferenceGradient },
    { "solver", "solver_invalid_options", caseSolverInvalidOptions },
    { "pipeline", "pipeline_rigid_full_surface", casePipelineRigidFullSurface },
    { "pipeline", "pipeline_bend_surface_and_normals", casePipelineBendSurfaceAndNormals },
    { "pipeline", "pipeline_morph_multi_bone", casePipelineMorphMultiBone },
    { "pipeline", "pipeline_repeated_and_reversed", casePipelineRepeatedAndReversed },
    { "pipeline", "pipeline_runtime_failures", casePipelineRuntimeFailures },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
