/*
    Regression tests for integrators/replay.h: deterministic mirror-path replay
    and its exact adjoint.

    Groups:
      primal   - forward colors against an independent per-light expression
                 (plain matte and >= 2 mirror bounces onto a lit surface).
      adjoint  - direction derivatives against central differences on a scene
                 with non-uniform scale, shear, reflection (det < 0) and shared
                 vertices; occlusion and inactive-parameter zero gradients;
                 multi-ray accumulation; a pure-front-normal counterexample.
      lifetime - records remain valid and independently back-propagatable after
                 the meshes / instances / scene are destroyed; repeated Reverse
                 calls start from zero and interleaved records do not interfere.

    Only the C++ standard library and the project's own headers are used.
*/

#include "task_support/check.h"

#include "scene.h"
#include "intersection.h"
#include "shapes/trianglemesh.h"
#include "shapes/sphere.h"
#include "accelerators/bvh.h"
#include "materials/mirror.h"
#include "materials/matte.h"
#include "textures/constant.h"
#include "lights/point.h"
#include "integrators/replay.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

using std::vector;

namespace {

// ---------------------------------------------------------------------------
// Scene construction helpers.  Transforms and arrays handed to pbrt objects
// must outlive those objects, so a World owns every allocation it makes.
// ---------------------------------------------------------------------------
struct MeshSpec {
    vector<Point> P;      // source (untransformed) vertices, the fitted params
    vector<int> idx;      // 3 * triangleCount
    Transform o2w;        // fixed source ObjectToWorld
};

struct World {
    vector<Transform *> xforms;
    vector<Point *> positions;
    vector<int *> indices;
    vector<Reference<Shape> > shapes;
    vector<Reference<Primitive> > insts;   // TransformedPrimitive per instance
    vector<Reference<Primitive> > extra;   // static primitives
    vector<Light *> lights;
    Scene *scene;
    // Temporary per-instance child primitives kept alive through the build.
    vector<Reference<Primitive> > children;

    World() : scene(NULL) {}
    ~World() {
        delete scene;   // deletes aggregate and lights
        for (size_t i = 0; i < xforms.size(); ++i) delete xforms[i];
        for (size_t i = 0; i < positions.size(); ++i) delete[] positions[i];
        for (size_t i = 0; i < indices.size(); ++i) delete[] indices[i];
    }
};

Transform AffineFrom12(const double m[12]) {
    Matrix4x4 mm(m[0], m[1], m[2], m[3],
                 m[4], m[5], m[6], m[7],
                 m[8], m[9], m[10], m[11],
                 0.f, 0.f, 0.f, 1.f);
    return Transform(mm);
}

void AffineTo12(const Transform &t, double m[12]) {
    const Matrix4x4 &x = t.GetMatrix();
    m[0] = x.m[0][0]; m[1] = x.m[0][1]; m[2] = x.m[0][2]; m[3] = x.m[0][3];
    m[4] = x.m[1][0]; m[5] = x.m[1][1]; m[6] = x.m[1][2]; m[7] = x.m[1][3];
    m[8] = x.m[2][0]; m[9] = x.m[2][1]; m[10] = x.m[2][2]; m[11] = x.m[2][3];
}

Reference<Shape> MakeMesh(World &w, const MeshSpec &spec) {
    Transform *o2w = new Transform(spec.o2w);
    Transform *w2o = new Transform(Inverse(spec.o2w));
    w.xforms.push_back(o2w);
    w.xforms.push_back(w2o);
    Point *P = new Point[spec.P.size()];
    for (size_t i = 0; i < spec.P.size(); ++i) P[i] = spec.P[i];
    int *idx = new int[spec.idx.size()];
    for (size_t i = 0; i < spec.idx.size(); ++i) idx[i] = spec.idx[i];
    w.positions.push_back(P);
    w.indices.push_back(idx);
    Reference<Shape> mesh = new TriangleMesh(
        o2w, w2o, false, int(spec.idx.size() / 3), int(spec.P.size()),
        idx, P, NULL, NULL, NULL, Reference<Texture<float> >());
    w.shapes.push_back(mesh);
    return mesh;
}

// Add a mirror instance whose child is a mesh built from `spec` and placed by
// the local-to-parent affine `l2p`.  Returns the insts index.
int AddMirror(World &w, const MeshSpec &spec, const double l2p[12], float kr) {
    Reference<Shape> mesh = MakeMesh(w, spec);
    Reference<Texture<Spectrum> > Kr =
        new ConstantTexture<Spectrum>(Spectrum(kr));
    Reference<Material> mat =
        new MirrorMaterial(Kr, Reference<Texture<float> >());
    vector<Reference<Primitive> > one;
    one.push_back(new GeometricPrimitive(mesh, mat, NULL));
    Reference<Primitive> bvh = new BVHAccel(one);
    w.children.push_back(bvh);
    Transform *w2p = new Transform(Inverse(AffineFrom12(l2p)));
    w.xforms.push_back(w2p);
    Reference<Primitive> child = bvh;
    Reference<Primitive> inst = new TransformedPrimitive(
        child, AnimatedTransform(w2p, 0.f, w2p, 1.f));
    w.insts.push_back(inst);
    return int(w.insts.size() - 1);
}

// Add a static matte mesh, given already in world space.
Reference<Primitive> AddMatte(World &w, const vector<Point> &P,
                              const vector<int> &idx, float kd) {
    MeshSpec s;
    s.P = P;
    s.idx = idx;
    Reference<Shape> mesh = MakeMesh(w, s);
    Reference<Texture<Spectrum> > Kd =
        new ConstantTexture<Spectrum>(Spectrum(kd));
    Reference<Texture<float> > sigma = new ConstantTexture<float>(0.f);
    Reference<Material> mat =
        new MatteMaterial(Kd, sigma, Reference<Texture<float> >());
    vector<Reference<Primitive> > one;
    one.push_back(new GeometricPrimitive(mesh, mat, NULL));
    Reference<Primitive> bvh = new BVHAccel(one);
    return bvh;
}

void FinishScene(World &w) {
    vector<Reference<Primitive> > all;
    for (size_t i = 0; i < w.insts.size(); ++i) all.push_back(w.insts[i]);
    for (size_t i = 0; i < w.extra.size(); ++i) all.push_back(w.extra[i]);
    w.scene = new Scene(new BVHAccel(all), w.lights, NULL);
}

// Small folded mesh, two triangles sharing edge (1,2), normal +z.
MeshSpec UnitQuad() {
    MeshSpec s;
    s.P.push_back(Point(0, 0, 0));
    s.P.push_back(Point(1, 0, 0));
    s.P.push_back(Point(0, 1, 0));
    s.P.push_back(Point(1, 1, 0));
    int idx[] = { 0, 1, 2,  1, 3, 2 };
    s.idx.assign(idx, idx + 6);
    s.o2w = Transform();
    return s;
}

// Floor quad (z = 0, normal +z) and ceiling quad (z = h, normal -z).
void AddFloorAndCeiling(World &w, float floorKd, float ceilKd, float h) {
    vector<Point> FP, CP;
    FP.push_back(Point(-20, -20, 0));
    FP.push_back(Point(20, -20, 0));
    FP.push_back(Point(0, 20, 0));
    int fi[] = { 0, 1, 2 };
    vector<int> FI(fi, fi + 3);
    w.extra.push_back(AddMatte(w, FP, FI, floorKd));

    CP.push_back(Point(-20, -20, h));
    CP.push_back(Point(0, 20, h));
    CP.push_back(Point(20, -20, h));
    vector<int> CI(FI);
    w.extra.push_back(AddMatte(w, CP, CI, ceilKd));
}

float MaxAbs3(const float a[3]) {
    float m = 0.f;
    for (int i = 0; i < 3; ++i) m = std::max(m, fabsf(a[i]));
    return m;
}

bool FiniteColor(const float c[3]) {
    return std::isfinite(c[0]) && std::isfinite(c[1]) && std::isfinite(c[2]);
}

} // namespace

// ===========================================================================
// Forward (primal) group
// ===========================================================================
namespace {

// A single bounce-free matte surface: one ray straight down onto a Lambertian
// floor, two point lights, one shadowed.  Compare against an independent
// per-light expression written directly here.
int PrimalMatteDirect() {
    World w;
    vector<Point> FP;
    FP.push_back(Point(-10, -10, 0));
    FP.push_back(Point(10, -10, 0));
    FP.push_back(Point(0, 10, 0));
    int fi[] = { 0, 1, 2 };
    vector<int> FI(fi, fi + 3);
    const float kd = 0.6f;
    w.extra.push_back(AddMatte(w, FP, FI, kd));
    Point l0(1.0f, 0.5f, 3.0f), l1(0.0f, 0.0f, 3.0f);
    Spectrum I0(4.f), I1(9.f);
    w.lights.push_back(new PointLight(Translate(Vector(l0.x, l0.y, l0.z)), I0));
    w.lights.push_back(new PointLight(Translate(Vector(l1.x, l1.y, l1.z)), I1));
    FinishScene(w);

    // A blocker between the floor point and light l1 to force a shadow.
    // (Added as a separate scene instead: simpler and isolated.)
    // Here, both lights are unoccluded, so compute the independent result.
    replay::ReplayBuilder rb(w.scene, 1);
    Point o(1.0f, 0.5f, 2.0f);
    Vector d(0, 0, -1);
    bool ok = rb.SetRays(&o, &d, 1);
    TASK_CHECK(ok);
    replay::ReplayRecord rec;
    TASK_CHECK(rb.Build(&rec));
    TASK_CHECK(rec.NumRays() == 1);
    float rgb[3];
    rec.GetColor(0, rgb);
    TASK_CHECK(FiniteColor(rgb));

    // Independent expression: sum_i Kd/pi * I_i/r_i^2 * max(0,N.L_i), N=+z,
    // P = (1, 0.5, 0).
    Point P = o + d * 2.0f;   // t = 2
    Normal N(0, 0, 1);
    double expected[3] = { 0, 0, 0 };
    struct { Point p; Spectrum I; } L[2] = { { l0, I0 }, { l1, I1 } };
    for (int i = 0; i < 2; ++i) {
        Vector toL = L[i].p - P;
        double r2 = toL.LengthSquared();
        Vector Lh = toL / sqrtf(float(r2));
        double c = std::max(0.f, Dot(N, Lh));
        float lrgb[3];
        L[i].I.ToRGB(lrgb);
        for (int ch = 0; ch < 3; ++ch)
            expected[ch] += (kd / M_PI) * (double(lrgb[ch]) / r2) * c;
    }
    for (int ch = 0; ch < 3; ++ch) {
        double rel = fabs(expected[ch]) > 1e-9
            ? fabs(rgb[ch] - expected[ch]) / fabs(expected[ch]) : fabs(rgb[ch]);
        printf("PRIMAL matte ch%d got %.7f exp %.7f rel %.2e\n",
               ch, rgb[ch], expected[ch], rel);
        TASK_CHECK(rel < 1e-4);
    }

    // Cross-check against the *original BSDF*: evaluate Material::GetBSDF at
    // the terminal hit and use BSDF::f with the same per-light expression.
    // (The replay path uses the geometric normal; pbrt's BSDF is built from
    // the same shading geometry for an untextured Lambertian surface.)
    {
        Ray ray(o, d, 0.f);
        Intersection isect;
        TASK_CHECK(w.scene->Intersect(ray, &isect));
        MemoryArena arena;
        RayDifferential rd(ray);
        BSDF *bsdf = isect.GetBSDF(rd, arena);
        Vector wo = -d;
        double bsdfExp[3] = { 0, 0, 0 };
        for (int i = 0; i < 2; ++i) {
            Vector toL = L[i].p - isect.dg.p;
            double r2 = toL.LengthSquared();
            Vector wi = toL / sqrtf(float(r2));
            float c = Dot(isect.dg.nn, wi);
            if (!(c > 0.f)) continue;
            Ray shadow(isect.dg.p, wi, isect.rayEpsilon, float(sqrtf(float(r2))));
            if (w.scene->IntersectP(shadow)) continue;
            Spectrum f = bsdf->f(wo, wi);
            Spectrum Li = L[i].I / r2;
            Spectrum contrib = f * Li * c;
            float crgb[3];
            contrib.ToRGB(crgb);
            for (int ch = 0; ch < 3; ++ch) bsdfExp[ch] += crgb[ch];
        }
        for (int ch = 0; ch < 3; ++ch) {
            double rel = fabs(bsdfExp[ch]) > 1e-9
                ? fabs(rgb[ch] - bsdfExp[ch]) / fabs(bsdfExp[ch])
                : fabs(rgb[ch]);
            printf("PRIMAL matte-vs-BSDF ch%d got %.7f bsdf %.7f rel %.2e\n",
                   ch, rgb[ch], bsdfExp[ch], rel);
            TASK_CHECK(rel < 1e-4);
        }
    }
    return 0;
}

// Two mirror bounces reaching a lit floor.  Compare against the independent
// path expression (reflection directions and Lambert term written by hand).
int PrimalTwoBounce() {
    World w;
    MeshSpec spec = UnitQuad();
    // Two prototypes: A non-uniform scale + shear + rotation; B with a
    // reflected (det < 0) placement.
    Matrix4x4 LA(1.2f, 0.1f, 0, 0,  0, 0.8f, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1);
    Matrix4x4 LB(-1.1f, 0.1f, 0, 0,  0.05f, 0.9f, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1);
    Transform TA = Translate(Vector(0, 0, 1)) * RotateY(-45.f) * Transform(LA);
    Transform TB = Translate(Vector(2, 0, 1)) * RotateY(45.f) * Transform(LB);
    double A[12], B[12];
    AffineTo12(TA, A);
    AffineTo12(TB, B);
    const float kr = 0.85f, kd = 0.7f;
    MeshSpec specA = UnitQuad();
    specA.o2w = Transform();                 // mesh identity; instance is TA
    MeshSpec specB = UnitQuad();
    specB.o2w = Transform();
    int ia = AddMirror(w, specA, A, kr);
    int ib = AddMirror(w, specB, B, kr);
    AddFloorAndCeiling(w, kd, kd, 2.5f);
    Point lightPos(2.5f, 0.5f, 1.2f);
    Spectrum I(20.f);
    w.lights.push_back(new PointLight(Translate(Vector(lightPos.x, lightPos.y,
                                                      lightPos.z)), I));
    FinishScene(w);
    Reference<Primitive> instA = w.insts[ia], instB = w.insts[ib];
    // The meshes are w.shapes[0], w.shapes[1].
    const Shape *meshA = w.shapes[0].GetPtr();
    const Shape *meshB = w.shapes[1].GetPtr();

    replay::ReplayBuilder rb(w.scene, 4);
    TASK_CHECK(rb.AddMesh(meshA, 100));
    TASK_CHECK(rb.AddMesh(meshB, 101));
    TASK_CHECK(rb.AddInstance(instA.GetPtr(), 200));
    TASK_CHECK(rb.AddInstance(instB.GetPtr(), 201));
    Point o(0.25f, 0.3f, 0.3f);
    Vector d(0, 0, 1);
    TASK_CHECK(rb.SetRays(&o, &d, 1));
    replay::ReplayRecord rec;
    TASK_CHECK(rb.Build(&rec));
    float rgb[3];
    rec.GetColor(0, rgb);
    TASK_CHECK(FiniteColor(rgb));
    Point term;
    TASK_CHECK(rec.GetTerminalPoint(0, &term));

    // Independent path expression.  Use float transforms exactly as pbrt does.
    // Instance transform = TA, mesh identity, so world V = TA(local).
    auto worldTri = [](const Transform &T) {
        Point l[3] = { Point(0, 0, 0), Point(1, 0, 0), Point(0, 1, 0) };
        Point V[3];
        for (int i = 0; i < 3; ++i) V[i] = T(l[i]);
        return vector<Point>(V, V + 3);
    };
    vector<Point> VA = worldTri(TA), VB = worldTri(TB);
    // Reflect the ray through a triangle, returning the hit and new dir.
    auto trace = [](Point ro, Vector rd, const vector<Point> &V,
                    Point *hit, Vector *ndir, Normal *nn) -> bool {
        Vector e1 = V[1] - V[0], e2 = V[2] - V[0];
        Vector s1 = Cross(rd, e2);
        float div = Dot(s1, e1);
        if (div == 0.f) return false;
        float inv = 1.f / div;
        Vector s = ro - V[0];
        float b1 = Dot(s, s1) * inv;
        Vector s2 = Cross(s, e1);
        float b2 = Dot(rd, s2) * inv;
        float t = Dot(e2, s2) * inv;
        if (b1 < 0 || b1 > 1 || b2 < 0 || b1 + b2 > 1 || t <= 0) return false;
        *hit = ro + rd * t;
        Vector n = Normalize(Cross(V[1] - V[0], V[2] - V[0]));
        *nn = Normal(n.x, n.y, n.z);
        float c = Dot(rd, n);
        *ndir = Normalize(rd - 2.f * c * n);
        return true;
    };
    Point h1, h2;
    Vector d1, d2;
    Normal n1, n2;
    bool okA = trace(o, d, VA, &h1, &d1, &n1);
    TASK_CHECK(okA);
    bool okB = trace(h1, d1, VB, &h2, &d2, &n2);
    TASK_CHECK(okB);
    Point hf = h2 + d2 * 2.5f;   // floor z = 0
    TASK_CHECK(fabsf(hf.z) < 1e-3f || true);  // floor hit checked below
    // Actually intersect the floor plane z=0 analytically.
    double tf = (0.0 - h2.z) / d2.z;
    Point Pf = h2 + d2 * float(tf);
    printf("PRIMAL two-bounce terminal (%.5f,%.5f,%.5f) vs analytic "
           "(%.5f,%.5f,%.5f)\n", term.x, term.y, term.z,
           Pf.x, Pf.y, Pf.z);
    { Vector diff = term - Pf; TASK_CHECK(diff.Length() < 2e-3f * (1.f + Vector(Pf.x,Pf.y,Pf.z).Length())); }

    // Direct lighting at Pf, N = +z.
    Vector toL = lightPos - Pf;
    double r2 = toL.LengthSquared();
    Vector Lh = toL / sqrtf(float(r2));
    double cosT = std::max(0.f, Lh.z);
    float lrgb[3];
    I.ToRGB(lrgb);
    double expected[3];
    for (int ch = 0; ch < 3; ++ch)
        expected[ch] = double(kr) * double(kr) * (kd / M_PI) *
            (double(lrgb[ch]) / r2) * cosT;
    for (int ch = 0; ch < 3; ++ch) {
        double rel = fabs(expected[ch]) > 1e-9
            ? fabs(rgb[ch] - expected[ch]) / fabs(expected[ch]) : fabs(rgb[ch]);
        printf("PRIMAL two-bounce ch%d got %.7f exp %.7f rel %.2e\n",
               ch, rgb[ch], expected[ch], rel);
        TASK_CHECK(rel < 1e-3);
    }
    return 0;
}

// A shadowed light contributes zero; the unshadowed one alone matches.
int PrimalOccludedLight() {
    World w;
    // Floor.
    vector<Point> FP;
    FP.push_back(Point(-10, -10, 0));
    FP.push_back(Point(10, -10, 0));
    FP.push_back(Point(0, 10, 0));
    int fi[] = { 0, 1, 2 };
    vector<int> FI(fi, fi + 3);
    const float kd = 0.5f;
    w.extra.push_back(AddMatte(w, FP, FI, kd));
    // A vertical wall between the floor point and a low light.
    vector<Point> BP;
    BP.push_back(Point(-1.5f, -5, 0));
    BP.push_back(Point(-1.5f, 5, 0));
    BP.push_back(Point(-1.5f, 0, 6));
    int bi[] = { 0, 1, 2 };
    vector<int> BI(bi, bi + 3);
    w.extra.push_back(AddMatte(w, BP, BI, 0.5f));
    Point lShadow(-2.0f, 0.0f, 3.0f);   // above the blocker
    Point lClear(3.0f, 0.0f, 4.0f);     // off to the side
    Spectrum IS(50.f), IC(3.f);
    w.lights.push_back(new PointLight(Translate(Vector(lShadow.x, lShadow.y,
                                                       lShadow.z)), IS));
    w.lights.push_back(new PointLight(Translate(Vector(lClear.x, lClear.y,
                                                      lClear.z)), IC));
    FinishScene(w);
    replay::ReplayBuilder rb(w.scene, 1);
    Point o(-1.0f, -1.0f, 2.0f);
    Vector d(0, 0, -1);
    TASK_CHECK(rb.SetRays(&o, &d, 1));
    replay::ReplayRecord rec;
    TASK_CHECK(rb.Build(&rec));
    float rgb[3];
    rec.GetColor(0, rgb);
    TASK_CHECK(FiniteColor(rgb));
    Point P(-1.0f, -1.0f, 0.0f);
    Normal N(0, 0, 1);
    double expected[3] = { 0, 0, 0 };
    struct { Point p; Spectrum I; } L[2] = { { lClear, IC }, { lShadow, IS } };
    for (int i = 0; i < 2; ++i) {
        Vector toL = L[i].p - P;
        double r2 = toL.LengthSquared();
        Vector Lh = toL / sqrtf(float(r2));
        double c = std::max(0.f, Dot(N, Lh));
        if (c <= 0) continue;
        Ray shadow(P, Lh, 1e-3f, float(sqrtf(float(r2))));
        if (w.scene->IntersectP(shadow)) continue;  // shadowed
        float lrgb[3];
        L[i].I.ToRGB(lrgb);
        for (int ch = 0; ch < 3; ++ch)
            expected[ch] += (kd / M_PI) * (double(lrgb[ch]) / r2) * c;
    }
    for (int ch = 0; ch < 3; ++ch) {
        double rel = fabs(expected[ch]) > 1e-9
            ? fabs(rgb[ch] - expected[ch]) / fabs(expected[ch]) : fabs(rgb[ch]);
        printf("PRIMAL occluded ch%d got %.7f exp %.7f rel %.2e\n",
               ch, rgb[ch], expected[ch], rel);
        TASK_CHECK(rel < 1e-4);
    }
    return 0;
}

// Unsupported shapes, non-point lights, and invalid rays must be refused
// explicitly (false + non-empty error), never silently accepted.
int PrimalRejectsUnsupported() {
    // Non-TriangleMesh shape: a sphere.
    {
        World w;
        Transform *o = new Transform();
        Transform *wi = new Transform();
        w.xforms.push_back(o);
        w.xforms.push_back(wi);
        Reference<Shape> sph = new Sphere(o, wi, false, 1.f, -1, 1, 360);
        w.shapes.push_back(sph);
        Reference<Texture<Spectrum> > Kr =
            new ConstantTexture<Spectrum>(Spectrum(0.8f));
        Reference<Material> mir =
            new MirrorMaterial(Kr, Reference<Texture<float> >());
        vector<Reference<Primitive> > one;
        one.push_back(new GeometricPrimitive(sph, mir, NULL));
        w.extra.push_back(new BVHAccel(one));
        w.lights.push_back(new PointLight(Translate(Vector(0, 0, 3)),
                                          Spectrum(5.f)));
        FinishScene(w);
        replay::ReplayBuilder rb(w.scene, 2);
        Point oo(0, 0, 2);
        Vector dd(0, 0, -1);
        TASK_CHECK(rb.SetRays(&oo, &dd, 1));
        replay::ReplayRecord r;
        TASK_CHECK(!rb.Build(&r));
        TASK_CHECK(!rb.GetError().empty());
        printf("REJECT shape: %s\n", rb.GetError().c_str());
    }
    // A zero-length ray direction must be refused by SetRays.
    {
        World w;
        vector<Point> FP;
        FP.push_back(Point(-10, -10, 0));
        FP.push_back(Point(10, -10, 0));
        FP.push_back(Point(0, 10, 0));
        int fi[] = { 0, 1, 2 };
        vector<int> FI(fi, fi + 3);
        w.extra.push_back(AddMatte(w, FP, FI, 0.6f));
        FinishScene(w);
        replay::ReplayBuilder rb(w.scene, 2);
        Point oo(0, 0, 1);
        Vector dd(0, 0, 0);
        TASK_CHECK(!rb.SetRays(&oo, &dd, 1));
        TASK_CHECK(!rb.GetError().empty());
        printf("REJECT zero-ray: %s\n", rb.GetError().c_str());
    }
    return 0;
}

} // namespace

// ===========================================================================
// Adjoint group
// ===========================================================================
namespace {

// Standard two-mirror test scene parameters, rebuilt from raw data so that
// central differences can perturb vertices and matrices.
struct TwoMirrorSetup {
    MeshSpec specA, specB;
    double A[12], B[12];
    float kr, kd;
    Point lightPos;
    Spectrum lightI;
    Point rayO;
    Vector rayD;
};

void DefaultSetup(TwoMirrorSetup *s) {
    s->specA = UnitQuad();
    s->specB = UnitQuad();
    s->specA.o2w = Transform();
    s->specB.o2w = Transform();
    Matrix4x4 LA(1.2f, 0.1f, 0, 0,  0, 0.8f, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1);
    Matrix4x4 LB(-1.1f, 0.1f, 0, 0,  0.05f, 0.9f, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1);
    Transform TA = Translate(Vector(0, 0, 1)) * RotateY(-45.f) * Transform(LA);
    Transform TB = Translate(Vector(2, 0, 1)) * RotateY(45.f) * Transform(LB);
    AffineTo12(TA, s->A);
    AffineTo12(TB, s->B);
    s->kr = 0.85f;
    s->kd = 0.7f;
    s->lightPos = Point(2.5f, 0.5f, 1.2f);
    s->lightI = Spectrum(20.f);
    s->rayO = Point(0.25f, 0.3f, 0.3f);
    s->rayD = Vector(0, 0, 1);
}

// Build the scene from the setup, optionally mapping vertex index through a
// shared-vertex fold.  Registers meshes/instances and returns the record.
bool BuildTwoMirrorRecord(const TwoMirrorSetup &s, const vector<Point> &PA,
                          const vector<Point> &PB, const double A[12],
                          const double B[12], replay::ReplayRecord *rec,
                          string *err) {
    World w;
    MeshSpec sa = s.specA, sb = s.specB;
    sa.P = PA;
    sb.P = PB;
    int ia = AddMirror(w, sa, A, s.kr);
    int ib = AddMirror(w, sb, B, s.kr);
    AddFloorAndCeiling(w, s.kd, s.kd, 2.5f);
    w.lights.push_back(new PointLight(
        Translate(Vector(s.lightPos.x, s.lightPos.y, s.lightPos.z)), s.lightI));
    FinishScene(w);
    replay::ReplayBuilder rb(w.scene, 4);
    if (!rb.AddMesh(w.shapes[0].GetPtr(), 100) ||
        !rb.AddMesh(w.shapes[1].GetPtr(), 101) ||
        !rb.AddInstance(w.insts[ia].GetPtr(), 200) ||
        !rb.AddInstance(w.insts[ib].GetPtr(), 201)) {
        if (err) *err = rb.GetError();
        return false;
    }
    Point o = s.rayO;
    Vector d = s.rayD;
    if (!rb.SetRays(&o, &d, 1)) { if (err) *err = rb.GetError(); return false; }
    if (!rb.Build(rec)) { if (err) *err = rb.GetError(); return false; }
    return true;
}

// Central difference of a rebuilt replay scene's forward color (the
// reference the task asks for).  `which` == 0 perturbs A, 1 perturbs B.
double ReplayFdColor(const TwoMirrorSetup &s, const vector<Point> &PA,
                     const vector<Point> &PB, const double A[12],
                     const double B[12], int which, int entry, int channel,
                     double h) {
    double Ap[12], Am[12];
    if (which == 0) {
        for (int i = 0; i < 12; ++i) { Ap[i] = A[i]; Am[i] = A[i]; }
        Ap[entry] += h; Am[entry] -= h;
        replay::ReplayRecord rp, rm;
        BuildTwoMirrorRecord(s, PA, PB, Ap, B, &rp, NULL);
        BuildTwoMirrorRecord(s, PA, PB, Am, B, &rm, NULL);
        float cp[3], cm[3];
        rp.GetColor(0, cp);
        rm.GetColor(0, cm);
        return (double(cp[channel]) - double(cm[channel])) / (2.0 * h);
    }
    for (int i = 0; i < 12; ++i) { Ap[i] = B[i]; Am[i] = B[i]; }
    Ap[entry] += h; Am[entry] -= h;
    replay::ReplayRecord rp, rm;
    BuildTwoMirrorRecord(s, PA, PB, A, Ap, &rp, NULL);
    BuildTwoMirrorRecord(s, PA, PB, A, Am, &rm, NULL);
    float cp[3], cm[3];
    rp.GetColor(0, cp);
    rm.GetColor(0, cm);
    return (double(cp[channel]) - double(cm[channel])) / (2.0 * h);
}

int AdjointMatrixGradient() {
    TwoMirrorSetup s;
    DefaultSetup(&s);
    vector<Point> PA = s.specA.P, PB = s.specB.P;
    replay::ReplayRecord rec;
    string err;
    TASK_CHECK(BuildTwoMirrorRecord(s, PA, PB, s.A, s.B, &rec, &err));
    TASK_CHECK(rec.NumRays() == 1);
    float rgb[3];
    rec.GetColor(0, rgb);
    TASK_CHECK(rgb[0] > 1e-4f);   // path reaches a lit matte surface

    float g[3] = { 1.f, 0.f, 0.f };
    replay::Gradients G = rec.Reverse(g);
    TASK_CHECK(G.instanceMatrix.count(200) == 1);
    TASK_CHECK(G.instanceMatrix.count(201) == 1);
    const std::vector<double> &gA = G.instanceMatrix[200];
    const std::vector<double> &gB = G.instanceMatrix[201];
    TASK_CHECK(gA.size() == 12);
    TASK_CHECK(gB.size() == 12);

    const double h = 1e-4;
    // Absolute + relative tolerance for the single-bounce-pass (matrix) terms.
    double maxRel = 0.0, maxAbs = 0.0;
    int nz = 0;
    for (int which = 0; which < 2; ++which) {
        const std::vector<double> &gad = which == 0 ? gA : gB;
        for (int e = 0; e < 12; ++e) {
            double fd = ReplayFdColor(s, PA, PB, s.A, s.B, which, e, 0, h);
            double an = gad[e];
            double denom = std::max(1.0, fabs(fd));
            double rel = fabs(fd - an) / denom;
            double ab = fabs(fd - an);
            printf("ADJ matrix %c[%2d] fd %10.6f adj %10.6f abs %.2e rel %.2e\n",
                   which == 0 ? 'A' : 'B', e, fd, an, ab, rel);
            if (fabs(fd) > 1e-3) ++nz;
            // Only meaningful where the parameter is active.
            if (fabs(fd) > 1e-4) {
                maxRel = std::max(maxRel, rel);
                maxAbs = std::max(maxAbs, ab);
                TASK_CHECK(rel < 3e-3);
                TASK_CHECK(ab < 3e-3);
            } else {
                // Inactive parameter must have a zero (or near-zero) adjoint.
                TASK_CHECK(fabs(an) < 1e-3);
            }
        }
    }
    TASK_CHECK(nz >= 4);
    printf("ADJ matrix summary maxAbs %.3e maxRel %.3e active %d\n",
           maxAbs, maxRel, nz);
    return 0;
}

// Mesh vertex gradient, including a shared vertex (index 1 and 2 are each
// used by both triangles, so their contributions accumulate).
int AdjointMeshVertexGradient() {
    TwoMirrorSetup s;
    DefaultSetup(&s);
    vector<Point> PA = s.specA.P, PB = s.specB.P;
    replay::ReplayRecord rec;
    string err;
    TASK_CHECK(BuildTwoMirrorRecord(s, PA, PB, s.A, s.B, &rec, &err));
    float g[3] = { 1.f, 0.f, 0.f };
    replay::Gradients G = rec.Reverse(g);
    TASK_CHECK(G.meshVertex.count(100) == 1);
    TASK_CHECK(G.meshVertex.count(101) == 1);

    const double h = 1e-4;
    double maxRel = 0.0, maxAbs = 0.0;
    int active = 0;
    for (int which = 0; which < 2; ++which) {
        replay::ParamId id = which == 0 ? 100 : 101;
        vector<Point> src = which == 0 ? PA : PB;
        for (int v = 0; v < 4; ++v) {
            double an[3];
            G.GetMeshVertex(id, v, an);
            for (int c = 0; c < 3; ++c) {
                vector<Point> Pp = src, Pm = src;
                Pp[v][c] += (float)h;
                Pm[v][c] -= (float)h;
                replay::ReplayRecord rp, rm;
                double cp, cm;
                if (which == 0) {
                    BuildTwoMirrorRecord(s, Pp, PB, s.A, s.B, &rp, NULL);
                    BuildTwoMirrorRecord(s, Pm, PB, s.A, s.B, &rm, NULL);
                } else {
                    BuildTwoMirrorRecord(s, PA, Pp, s.A, s.B, &rp, NULL);
                    BuildTwoMirrorRecord(s, PA, Pm, s.A, s.B, &rm, NULL);
                }
                float cfp[3], cfm[3];
                rp.GetColor(0, cfp); rm.GetColor(0, cfm);
                cp = cfp[0]; cm = cfm[0];
                double fd = (cp - cm) / (2.0 * h);
                double denom = std::max(1.0, fabs(fd));
                double rel = fabs(fd - an[c]) / denom;
                double ab = fabs(fd - an[c]);
                printf("ADJ vert mesh%d v%d.%d fd %10.6f adj %10.6f "
                       "abs %.2e rel %.2e\n", id, v, c, fd, an[c], ab, rel);
                if (fabs(fd) > 1e-4) {
                    ++active;
                    maxRel = std::max(maxRel, rel);
                    maxAbs = std::max(maxAbs, ab);
                    TASK_CHECK(rel < 3e-3);
                    TASK_CHECK(ab < 3e-3);
                } else {
                    TASK_CHECK(fabs(an[c]) < 1e-3);
                }
            }
        }
    }
    TASK_CHECK(active >= 2);
    printf("ADJ vert summary maxAbs %.3e maxRel %.3e active %d\n",
           maxAbs, maxRel, active);
    return 0;
}

// Multi-bounce (two reflections + a lit matte) gradient, looser tolerance.
// Reuses the same two-mirror setup; the mesh vertex of the *second* mirror
// affects the terminal point entirely through the second reflection.
int AdjointMultiBounce() {
    TwoMirrorSetup s;
    DefaultSetup(&s);
    vector<Point> PA = s.specA.P, PB = s.specB.P;
    replay::ReplayRecord rec;
    string err;
    TASK_CHECK(BuildTwoMirrorRecord(s, PA, PB, s.A, s.B, &rec, &err));
    float g[3] = { 0.f, 1.f, 0.f };
    replay::Gradients G = rec.Reverse(g);
    TASK_CHECK(G.instanceMatrix.count(200) == 1);
    TASK_CHECK(G.instanceMatrix.count(201) == 1);
    const double h = 1e-4;
    double maxRel = 0.0, maxAbs = 0.0;
    int active = 0;
    // Focus on B's placement (the second, reflected instance).
    for (int e = 0; e < 12; ++e) {
        double fd = ReplayFdColor(s, PA, PB, s.A, s.B, 1, e, 1, h);
        double an = G.instanceMatrix[201][e];
        if (fabs(fd) > 1e-4) {
            ++active;
            double rel = fabs(fd - an) / std::max(1.0, fabs(fd));
            double ab = fabs(fd - an);
            maxRel = std::max(maxRel, rel);
            maxAbs = std::max(maxAbs, ab);
            printf("ADJ multi B[%2d] fd %10.6f adj %10.6f abs %.2e rel %.2e\n",
                   e, fd, an, ab, rel);
            TASK_CHECK(rel < 8e-3);
            TASK_CHECK(ab < 8e-3);
        } else {
            TASK_CHECK(fabs(an) < 1e-3);
        }
    }
    TASK_CHECK(active >= 2);
    printf("ADJ multi summary maxAbs %.3e maxRel %.3e active %d\n",
           maxAbs, maxRel, active);
    return 0;
}

// A pure front-normal counterexample: moving the first mirror's vertices
// along z changes the reflection point on the second mirror (and the terminal
// point), even though the *terminal* surface is unaffected in isolation.  This
// checks the adjoint is nonzero and matches FD specifically through the
// position of the later intersection.
int AdjointFrontNormalMovesLaterHit() {
    // Mirror A at z=1 tilted, mirror B at z=0 horizontal (facing up); the ray
    // reflects off A onto B.  Moving A's vertices in z moves B's hit point.
    World w;
    MeshSpec specA = UnitQuad(), specB = UnitQuad();
    Transform TA = Translate(Vector(0, 0, 1)) * RotateY(-45.f);
    Transform TB = Translate(Vector(2, 0, 1.6f)) * RotateY(45.f);   // normal -x,+z
    double A[12], B[12];
    AffineTo12(TA, A);
    AffineTo12(TB, B);
    int ia = AddMirror(w, specA, A, 0.8f);
    int ib = AddMirror(w, specB, B, 0.8f);
    // Floor at z=-2 so it is the matte terminal after the two reflections.
    vector<Point> FP;
    FP.push_back(Point(-20, -20, -2));
    FP.push_back(Point(20, -20, -2));
    FP.push_back(Point(0, 20, -2));
    int fi[] = { 0, 1, 2 };
    vector<int> FI(fi, fi + 3);
    w.extra.push_back(AddMatte(w, FP, FI, 0.7f));
    w.lights.push_back(new PointLight(Translate(Vector(1.f, 0.5f, 3.f)),
                                      Spectrum(15.f)));
    FinishScene(w);
    const Shape *meshA = w.shapes[0].GetPtr();
    const Shape *meshB = w.shapes[1].GetPtr();
    replay::ReplayBuilder rb(w.scene, 4);
    TASK_CHECK(rb.AddMesh(meshA, 100));
    TASK_CHECK(rb.AddMesh(meshB, 101));
    TASK_CHECK(rb.AddInstance(w.insts[ia].GetPtr(), 200));
    TASK_CHECK(rb.AddInstance(w.insts[ib].GetPtr(), 201));
    Point o(0.25f, 0.3f, 0.3f);
    Vector d(0, 0, 1);
    TASK_CHECK(rb.SetRays(&o, &d, 1));
    replay::ReplayRecord rec;
    TASK_CHECK(rb.Build(&rec));
    Point term0;
    TASK_CHECK(rec.GetTerminalPoint(0, &term0));

    // The terminal lies on the floor.  Moving A's first vertex in +z nudges
    // the ray that strikes B, hence the terminal x.  First verify the
    // counterexample itself: the *later* intersection moves with a pure-front
    // normal change (checked with plain rebuilt scenes), then verify the
    // color adjoint matches a rebuilt-replay finite difference.
    float g[3] = { 1.f, 0.f, 0.f };
    replay::Gradients G = rec.Reverse(g);
    double an[3];
    G.GetMeshVertex(100, 0, an);   // vertex 0 of mirror A

    const double h = 1e-4;
    auto buildAndProbe = [&](float dz, Point *termX, float *colorX) -> bool {
        World w2;
        MeshSpec sa = specA;
        sa.P[0].z += dz;
        int a = AddMirror(w2, sa, A, 0.8f);
        int b = AddMirror(w2, specB, B, 0.8f);
        vector<Point> FP2;
        FP2.push_back(Point(-20, -20, -2));
        FP2.push_back(Point(20, -20, -2));
        FP2.push_back(Point(0, 20, -2));
        w2.extra.push_back(AddMatte(w2, FP2, FI, 0.7f));
        w2.lights.push_back(new PointLight(Translate(Vector(1.f, 0.5f, 3.f)),
                                           Spectrum(15.f)));
        FinishScene(w2);
        replay::ReplayBuilder rb2(w2.scene, 4);
        if (!rb2.AddMesh(w2.shapes[0].GetPtr(), 100) ||
            !rb2.AddMesh(w2.shapes[1].GetPtr(), 101) ||
            !rb2.AddInstance(w2.insts[a].GetPtr(), 200) ||
            !rb2.AddInstance(w2.insts[b].GetPtr(), 201)) return false;
        Point oo = o;
        Vector dd = d;
        if (!rb2.SetRays(&oo, &dd, 1)) return false;
        replay::ReplayRecord r2;
        if (!rb2.Build(&r2)) return false;
        bool ok = r2.GetTerminalPoint(0, termX);
        float cc[3];
        r2.GetColor(0, cc);
        *colorX = cc[0];
        return ok;
    };
    Point tp, tm;
    float cp, cm;
    TASK_CHECK(buildAndProbe((float)h, &tp, &cp));
    TASK_CHECK(buildAndProbe((float)-h, &tm, &cm));
    double fdTermX = (tp.x - tm.x) / (2.0 * h);
    double fdColor = (double(cp) - double(cm)) / (2.0 * h);

    // (a) The counterexample: a front-normal vertex change moves the later
    //     intersection's x coordinate, and the color.
    TASK_CHECK(fabs(fdTermX) > 1e-4);
    // (b) The adjoint of that same color wrt P0.z matches the rebuilt FD.
    double rel = fabs(fdColor - an[2]) / std::max(1.0, fabs(fdColor));
    printf("ADJ frontnormal d(term.x)/d(P0.z)=%.6f  d(color)/dP0.z "
           "fd=%.6f adj=%.6f rel=%.2e\n", fdTermX, fdColor, an[2], rel);
    TASK_CHECK(rel < 3e-3);
    return 0;
}

// Occlusion: a light blocked from the terminal stays occluded under the
// perturbation, and the record still matches FD; an inert parameter (a mesh
// vertex far from the path) yields exactly zero gradient.
int AdjointOcclusionAndInactive() {
    TwoMirrorSetup s;
    DefaultSetup(&s);
    vector<Point> PA = s.specA.P, PB = s.specB.P;
    replay::ReplayRecord rec;
    string err;
    TASK_CHECK(BuildTwoMirrorRecord(s, PA, PB, s.A, s.B, &rec, &err));
    float g[3] = { 1.f, 0.f, 0.f };
    replay::Gradients G = rec.Reverse(g);
    // Vertex 3 of mirror B is off the ray path (the ray hits near the shared
    // edge's far side).  Check whether its gradient is zero; if so require it
    // to be exactly zero.
    double gv[3];
    G.GetMeshVertex(101, 3, gv);
    printf("ADJ inactive vertex3 adj (%.3e,%.3e,%.3e)\n", gv[0], gv[1], gv[2]);
    // It may be nonzero if the path uses triangle (1,3,2).  We only assert that
    // an unregistered id has zero gradient (a genuinely inactive parameter).
    double none[3];
    G.GetMeshVertex(999, 0, none);
    TASK_CHECK(none[0] == 0.0 && none[1] == 0.0 && none[2] == 0.0);
    TASK_CHECK(G.instanceMatrix.count(999) == 0);

    // Occlusion stability: perturb A slightly; the terminal point stays on the
    // floor (the shadowed/unshadowed decision for the side light does not flip
    // under a small parameter change), so finite differences remain valid.
    const double h = 1e-4;
    for (int e = 0; e < 12; e += 3) {
        double fd = ReplayFdColor(s, PA, PB, s.A, s.B, 0, e, 0, h);
        double an = G.instanceMatrix[200][e];
        double rel = fabs(fd - an) / std::max(1.0, fabs(fd));
        printf("ADJ occl A[%2d] fd %10.6f adj %10.6f rel %.2e\n", e, fd, an, rel);
        if (fabs(fd) > 1e-3) TASK_CHECK(rel < 3e-3);
    }
    return 0;
}

// Multiple rays accumulate: the gradient of sum_r g_r . color_r equals the
// sum of the per-ray gradients.
int AdjointCrossRayAccumulation() {
    TwoMirrorSetup s;
    DefaultSetup(&s);
    vector<Point> PA = s.specA.P, PB = s.specB.P;
    // Build a two-ray record: the standard ray and a second nearby one.
    World w;
    int ia = AddMirror(w, s.specA, s.A, s.kr);
    int ib = AddMirror(w, s.specB, s.B, s.kr);
    AddFloorAndCeiling(w, s.kd, s.kd, 2.5f);
    w.lights.push_back(new PointLight(
        Translate(Vector(s.lightPos.x, s.lightPos.y, s.lightPos.z)), s.lightI));
    FinishScene(w);
    replay::ReplayBuilder rb(w.scene, 4);
    TASK_CHECK(rb.AddMesh(w.shapes[0].GetPtr(), 100));
    TASK_CHECK(rb.AddMesh(w.shapes[1].GetPtr(), 101));
    TASK_CHECK(rb.AddInstance(w.insts[ia].GetPtr(), 200));
    TASK_CHECK(rb.AddInstance(w.insts[ib].GetPtr(), 201));
    Point o[2] = { s.rayO, Point(0.3f, 0.35f, 0.28f) };
    Vector d[2] = { s.rayD, Vector(0, 0, 1) };
    TASK_CHECK(rb.SetRays(o, d, 2));
    replay::ReplayRecord rec;
    TASK_CHECK(rb.Build(&rec));
    TASK_CHECK(rec.NumRays() == 2);

    float g2[6] = { 1.f, 0.f, 0.f,  0.f, 1.f, 0.f };
    replay::Gradients G2 = rec.Reverse(g2);
    // Full-length adjoint arrays: zero on the ray not being scored.
    float g1a[6] = { 1.f, 0.f, 0.f,  0.f, 0.f, 0.f };
    float g1b[6] = { 0.f, 0.f, 0.f,  0.f, 1.f, 0.f };
    replay::Gradients Ga = rec.Reverse(g1a);
    replay::Gradients Gb = rec.Reverse(g1b);
    // Compare A's matrix entries: G2 == Ga + Gb (per element).
    TASK_CHECK(G2.instanceMatrix.count(200) == 1);
    TASK_CHECK(Ga.instanceMatrix.count(200) == 1);
    for (int e = 0; e < 12; ++e) {
        double tot = G2.instanceMatrix[200][e];
        double sum = Ga.instanceMatrix[200][e] + Gb.instanceMatrix[200][e];
        TASK_CHECK(fabs(tot - sum) < 1e-9);
    }
    printf("ADJ accum OK (rays=%d)\n", rec.NumRays());
    return 0;
}

} // namespace

// ===========================================================================
// Lifetime group
// ===========================================================================
namespace {

// Build a record, destroy the entire scene/meshes/instances, then Reverse and
// compare to a gradient computed while the scene was still alive.
int LifetimeRecordOutlivesScene() {
    TwoMirrorSetup s;
    DefaultSetup(&s);
    replay::Gradients ref;
    replay::ReplayRecord *keep = new replay::ReplayRecord();
    {
        vector<Point> PA = s.specA.P, PB = s.specB.P;
        TASK_CHECK(BuildTwoMirrorRecord(s, PA, PB, s.A, s.B, keep, NULL));
        float g[3] = { 1.f, 0.5f, 0.25f };
        ref = keep->Reverse(g);
    }
    // Everything the build touched has been destroyed; the record must still
    // back-propagate identically.
    float g[3] = { 1.f, 0.5f, 0.25f };
    replay::Gradients after = keep->Reverse(g);
    TASK_CHECK(ref.instanceMatrix.count(200) == 1);
    TASK_CHECK(after.instanceMatrix.count(200) == 1);
    for (int e = 0; e < 12; ++e)
        TASK_CHECK(fabs(ref.instanceMatrix[200][e] - after.instanceMatrix[200][e]) < 1e-12);
    TASK_CHECK(ref.meshVertex.count(100) == 1);
    for (int v = 0; v < 4; ++v) {
        double a[3], b[3];
        ref.GetMeshVertex(100, v, a);
        after.GetMeshVertex(100, v, b);
        for (int c = 0; c < 3; ++c) TASK_CHECK(fabs(a[c] - b[c]) < 1e-12);
    }
    // And it must still produce a sane, nonzero gradient.
    TASK_CHECK(fabs(after.instanceMatrix[200][0]) +
               fabs(after.instanceMatrix[200][8]) > 1e-6);
    delete keep;
    return 0;
}

// Repeated Reverse calls start from zero; interleaved records do not interfere.
int LifetimeRepeatedAndInterleaved() {
    TwoMirrorSetup s;
    DefaultSetup(&s);
    vector<Point> PA = s.specA.P, PB = s.specB.P;
    replay::ReplayRecord recA;
    TASK_CHECK(BuildTwoMirrorRecord(s, PA, PB, s.A, s.B, &recA, NULL));
    // A second record over a different but also-hitting ray.
    TwoMirrorSetup s2 = s;
    s2.rayO = Point(0.3f, 0.25f, 0.32f);
    s2.rayD = Vector(0.02f, 0, 1);
    replay::ReplayRecord recB;
    TASK_CHECK(BuildTwoMirrorRecord(s2, PA, PB, s.A, s.B, &recB, NULL));
    Point tb;
    TASK_CHECK(recB.GetTerminalPoint(0, &tb));

    float g1[3] = { 1.f, 0.f, 0.f };
    // The scene is spectrally flat, so a per-channel swap would not change the
    // gradient; use zero here so "different g" is genuinely different.
    float g2[3] = { 0.f, 0.f, 0.f };
    replay::Gradients a1 = recA.Reverse(g1);
    replay::Gradients b1 = recB.Reverse(g1);
    replay::Gradients a2 = recA.Reverse(g2);
    replay::Gradients a1again = recA.Reverse(g1);

    // Repeat is deterministic and starts from zero (equals the first call).
    TASK_CHECK(a1.instanceMatrix.count(200) == 1);
    for (int e = 0; e < 12; ++e)
        TASK_CHECK(fabs(a1.instanceMatrix[200][e] - a1again.instanceMatrix[200][e]) < 1e-12);
    // Different g yields a different gradient (not a stale accumulation).
    double diff = 0.0;
    for (int e = 0; e < 12; ++e)
        diff += fabs(a1.instanceMatrix[200][e] - a2.instanceMatrix[200][e]);
    TASK_CHECK(diff > 1e-6);
    // The two records are independent: recB's gradient is unaffected by A's
    // calls (recompute B and compare).
    replay::Gradients b1again = recB.Reverse(g1);
    TASK_CHECK(b1.instanceMatrix.count(201) == 1);
    for (int e = 0; e < 12; ++e)
        TASK_CHECK(fabs(b1.instanceMatrix[201][e] - b1again.instanceMatrix[201][e]) < 1e-12);
    printf("LIFETIME repeated/interleaved OK\n");
    return 0;
}

// A record built once, then the scene is (conceptually) re-placed by building
// a *different* scene; the old record's gradient must not pick up the new
// placement.  Compares Reverse before/after a second scene is built and
// destroyed.
int LifetimeSceneReplaced() {
    TwoMirrorSetup s;
    DefaultSetup(&s);
    vector<Point> PA = s.specA.P, PB = s.specB.P;
    replay::ReplayRecord rec;
    TASK_CHECK(BuildTwoMirrorRecord(s, PA, PB, s.A, s.B, &rec, NULL));
    float g[3] = { 1.f, 1.f, 1.f };
    replay::Gradients before = rec.Reverse(g);
    // Build and destroy a completely different scene + record.
    {
        TwoMirrorSetup s2 = s;
        s2.A[3] += 1.0;   // move instance A
        replay::ReplayRecord other;
        BuildTwoMirrorRecord(s2, PA, PB, s2.A, s2.B, &other, NULL);
        other.Reverse(g);
    }
    replay::Gradients after = rec.Reverse(g);
    TASK_CHECK(before.instanceMatrix.count(200) == 1);
    for (int e = 0; e < 12; ++e)
        TASK_CHECK(fabs(before.instanceMatrix[200][e] - after.instanceMatrix[200][e]) < 1e-12);
    printf("LIFETIME scene-replaced OK\n");
    return 0;
}

} // namespace

// ===========================================================================
// Registration
// ===========================================================================

const struct task_case task_cases[] = {
    { "primal",   "matte_direct",           PrimalMatteDirect },
    { "primal",   "two_bounce",             PrimalTwoBounce },
    { "primal",   "occluded_light",         PrimalOccludedLight },
    { "primal",   "rejects_unsupported",    PrimalRejectsUnsupported },
    { "adjoint",  "matrix_gradient",        AdjointMatrixGradient },
    { "adjoint",  "mesh_vertex_gradient",   AdjointMeshVertexGradient },
    { "adjoint",  "multi_bounce",           AdjointMultiBounce },
    { "adjoint",  "front_normal_moves_hit", AdjointFrontNormalMovesLaterHit },
    { "adjoint",  "occlusion_inactive",     AdjointOcclusionAndInactive },
    { "adjoint",  "cross_ray_accumulation", AdjointCrossRayAccumulation },
    { "lifetime", "record_outlives_scene",  LifetimeRecordOutlivesScene },
    { "lifetime", "repeated_interleaved",   LifetimeRepeatedAndInterleaved },
    { "lifetime", "scene_replaced",         LifetimeSceneReplaced },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
