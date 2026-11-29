/*
    examples/replay_fit.cpp

    A no-window demonstration of integrators/replay.h: fit the placement of a
    mirror instance so that a fixed set of world rays produces target colors,
    using the exact adjoint from ReplayRecord::Reverse().

    Usage:  replay_fit <output-directory>

    Writes into <output-directory>:
      fit.ppm          - the fitted image (one row of pixels, one per ray)
      loss.txt         - the initial and final loss
      parameters.txt   - the initial and final 3x4 instance matrix

    The optimizer is plain gradient descent with a backtracking line search
    that keeps every step on the same mirror branch (small enough that the
    ray still hits the same source triangles).  Only the C++ standard library
    and the project's own headers are used.
*/

#include "scene.h"
#include "intersection.h"
#include "shapes/trianglemesh.h"
#include "accelerators/bvh.h"
#include "materials/mirror.h"
#include "materials/matte.h"
#include "textures/constant.h"
#include "lights/point.h"
#include "integrators/replay.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using std::string;
using std::vector;

namespace {

// ---------------------------------------------------------------------------
// A small fixed test scene: a folded mirror-in-instance (UnitQuad) placed by a
// local-to-parent affine `M`, a horizontal matte floor that the reflected ray
// lands on, and a point light.  A grid of rays shoots upward into the mirror.
// ---------------------------------------------------------------------------
struct SceneData {
    // Stable allocations, so pbrt's raw Transform pointers stay valid.
    vector<Transform *> xforms;
    vector<Point *> positions;
    vector<int *> indices;
    vector<Reference<Shape> > shapes;
    vector<Reference<Primitive> > insts;
    vector<Reference<Primitive> > extra;
    vector<Light *> lights;
    Scene *scene;
    // The mirror instance parameter (local-to-parent 3x4, row-major).
    int mirrorInstanceIndex;

    SceneData() : scene(NULL), mirrorInstanceIndex(-1) {}
    ~SceneData() {
        delete scene;
        for (size_t i = 0; i < xforms.size(); ++i) delete xforms[i];
        for (size_t i = 0; i < positions.size(); ++i) delete positions[i];
        for (size_t i = 0; i < indices.size(); ++i) delete indices[i];
    }
};

Transform AffineFrom12(const double m[12]) {
    Matrix4x4 mm(m[0], m[1], m[2], m[3],
                 m[4], m[5], m[6], m[7],
                 m[8], m[9], m[10], m[11],
                 0.f, 0.f, 0.f, 1.f);
    return Transform(mm);
}

Reference<Shape> MakeMesh(SceneData &d, const vector<Point> &P,
                          const vector<int> &idx, const Transform &o2w) {
    Transform *o = new Transform(o2w);
    Transform *wi = new Transform(Inverse(o2w));
    d.xforms.push_back(o);
    d.xforms.push_back(wi);
    Point *pp = new Point[P.size()];
    for (size_t i = 0; i < P.size(); ++i) pp[i] = P[i];
    int *ii = new int[idx.size()];
    for (size_t i = 0; i < idx.size(); ++i) ii[i] = idx[i];
    d.positions.push_back(pp);
    d.indices.push_back(ii);
    Reference<Shape> mesh = new TriangleMesh(
        o, wi, false, int(idx.size() / 3), int(P.size()), ii, pp, NULL, NULL,
        NULL, Reference<Texture<float> >());
    d.shapes.push_back(mesh);
    return mesh;
}

SceneData *BuildScene(const double M[12]) {
    SceneData *d = new SceneData;
    // Mirror prototype: a folded quad (shared vertices 1 and 2).
    vector<Point> P;
    P.push_back(Point(-0.6f, -0.6f, 0));
    P.push_back(Point(0.6f, -0.6f, 0));
    P.push_back(Point(-0.6f, 0.6f, 0));
    P.push_back(Point(0.6f, 0.6f, 0));
    int mi[] = { 0, 1, 2,  1, 3, 2 };
    vector<int> idx(mi, mi + 6);
    Reference<Shape> mmesh = MakeMesh(*d, P, idx, Transform());
    Reference<Texture<Spectrum> > Kr =
        new ConstantTexture<Spectrum>(Spectrum(0.9f));
    Reference<Material> mir =
        new MirrorMaterial(Kr, Reference<Texture<float> >());
    vector<Reference<Primitive> > mb;
    mb.push_back(new GeometricPrimitive(mmesh, mir, NULL));
    Reference<Primitive> bvh = new BVHAccel(mb);
    Transform *w2p = new Transform(Inverse(AffineFrom12(M)));
    d->xforms.push_back(w2p);
    Reference<Primitive> child = bvh;
    Reference<Primitive> inst = new TransformedPrimitive(
        child, AnimatedTransform(w2p, 0.f, w2p, 1.f));
    d->insts.push_back(inst);
    d->mirrorInstanceIndex = 0;

    // Matte floor at z = -1 (normal +z).
    vector<Point> FP;
    FP.push_back(Point(-50, -50, -1));
    FP.push_back(Point(50, -50, -1));
    FP.push_back(Point(0, 50, -1));
    int fi[] = { 0, 1, 2 };
    vector<int> FI(fi, fi + 3);
    Reference<Shape> fmesh = MakeMesh(*d, FP, FI, Transform());
    Reference<Texture<Spectrum> > Kd =
        new ConstantTexture<Spectrum>(Spectrum(0.65f));
    Reference<Texture<float> > sig = new ConstantTexture<float>(0.f);
    Reference<Material> mat =
        new MatteMaterial(Kd, sig, Reference<Texture<float> >());
    vector<Reference<Primitive> > fb;
    fb.push_back(new GeometricPrimitive(fmesh, mat, NULL));
    d->extra.push_back(new BVHAccel(fb));

    // A light above, off to one side.
    d->lights.push_back(new PointLight(Translate(Vector(2.0f, 1.0f, 3.0f)),
                                       Spectrum(30.f)));

    vector<Reference<Primitive> > all;
    for (size_t i = 0; i < d->insts.size(); ++i) all.push_back(d->insts[i]);
    for (size_t i = 0; i < d->extra.size(); ++i) all.push_back(d->extra[i]);
    d->scene = new Scene(new BVHAccel(all), d->lights, NULL);
    return d;
}

// The fixed rays (a small upward grid).
void MakeRays(vector<Point> *o, vector<Vector> *dir) {
    for (int iy = 0; iy < 3; ++iy)
        for (int ix = 0; ix < 5; ++ix) {
            float x = -0.4f + 0.2f * ix;
            float y = -0.2f + 0.2f * iy;
            o->push_back(Point(x, y, -0.9f));
            dir->push_back(Vector(0, 0, 1));
        }
}

// Build a record for the given matrix, or return false (unsupported path etc).
bool Forward(const vector<Point> &origins, const vector<Vector> &dirs,
             const double M[12], vector<float> *colors,
             replay::ReplayRecord *keep) {
    SceneData *d = BuildScene(M);
    replay::ReplayBuilder rb(d->scene, 4);
    bool ok = rb.AddMesh(d->shapes[0].GetPtr(), 100);
    ok = ok && rb.AddInstance(d->insts[0].GetPtr(), 200);
    ok = ok && rb.SetRays(&origins[0], &dirs[0], int(origins.size()));
    replay::ReplayRecord rec;
    if (ok) ok = rb.Build(&rec);
    delete d;
    if (!ok) return false;
    colors->resize(3 * origins.size());
    for (int i = 0; i < int(origins.size()); ++i)
        rec.GetColor(i, &(*colors)[3 * i]);
    if (keep) *keep = rec;
    return true;
}

double Loss(const vector<float> &got, const vector<float> &target) {
    double s = 0.0;
    for (size_t i = 0; i < got.size(); ++i) {
        double d = double(got[i]) - double(target[i]);
        s += d * d;
    }
    return 0.5 * s;
}

void WritePPM(const string &path, const vector<float> &colors, int w) {
    FILE *f = fopen(path.c_str(), "wb");
    if (!f) return;
    int h = int(colors.size() / 3) / w;
    if (h < 1) h = 1;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int i = 0; i < w * h; ++i) {
        unsigned char px[3];
        for (int c = 0; c < 3; ++c) {
            float v = colors[3 * i + c] / (1.f + colors[3 * i + c]);  // Reinhard
            v = v < 0 ? 0 : (v > 1 ? 1 : v);
            px[c] = (unsigned char)(v * 255.f + 0.5f);
        }
        fwrite(px, 1, 3, f);
    }
    fclose(f);
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s <output-directory>\n", argv[0]);
        return 2;
    }
    string outdir = argv[1];

    vector<Point> origins;
    vector<Vector> dirs;
    MakeRays(&origins, &dirs);
    const int nRays = int(origins.size());

    // Ground-truth placement and its colors (the target).
    double Mtrue[12] = {
        0.9, 0.1, 0.0, 0.10,
        0.0, 0.8, 0.0, 0.05,
        -0.2, 0.0, 1.0, 1.10 };
    vector<float> target;
    {
        replay::ReplayRecord rec;
        if (!Forward(origins, dirs, Mtrue, &target, &rec)) {
            fprintf(stderr, "target forward failed\n");
            return 1;
        }
    }

    // Start from a perturbed placement.
    double M[12] = {
        0.85, 0.15, 0.0, -0.05,
        0.05, 0.75, 0.0, -0.10,
        -0.25, 0.05, 1.05, 0.90 };

    double loss0 = 0.0, lossN = 0.0;
    vector<float> colors;
    {
        replay::ReplayRecord rec;
        if (!Forward(origins, dirs, M, &colors, &rec)) {
            fprintf(stderr, "initial forward failed\n");
            return 1;
        }
        loss0 = Loss(colors, target);
        double curLoss = loss0;

        // Gradient descent on the 12 matrix entries, with backtracking.
        double step = 5e-2;
        for (int iter = 0; iter < 200; ++iter) {
            // The RGB adjoint of the squared-error loss is 2*(got - target).
            vector<float> g(colors.size());
            for (size_t i = 0; i < g.size(); ++i)
                g[i] = 2.0f * (colors[i] - target[i]);  // d(0.5*sum d^2)
            replay::Gradients G = rec.Reverse(&g[0]);
            std::map<replay::ParamId, vector<double> >::const_iterator it =
                G.instanceMatrix.find(200);
            if (it == G.instanceMatrix.end()) break;
            const vector<double> &gm = it->second;

            // Normalize the direction so the step size is meaningful.
            double norm = 0.0;
            for (int k = 0; k < 12; ++k) norm += gm[k] * gm[k];
            norm = std::sqrt(norm);
            if (norm < 1e-14) break;

            bool improved = false;
            double trial = step;
            for (int bt = 0; bt < 24; ++bt) {
                double Mn[12];
                for (int k = 0; k < 12; ++k)
                    Mn[k] = M[k] - trial * gm[k] / norm;
                vector<float> cn;
                replay::ReplayRecord rn;
                if (!Forward(origins, dirs, Mn, &cn, &rn)) {
                    trial *= 0.5;
                    continue;
                }
                double ln = Loss(cn, target);
                if (ln < curLoss) {
                    // Accept only a strict decrease on the same branch (the
                    // steps are small, so the optical path is unchanged).
                    for (int k = 0; k < 12; ++k) M[k] = Mn[k];
                    colors.swap(cn);
                    rec = rn;
                    curLoss = ln;
                    improved = true;
                    break;
                }
                trial *= 0.5;
            }
            if (!improved) break;          // converged / off-branch
            step = std::min(trial * 2.0, 2e-1);
        }
        lossN = curLoss;
    }

    // Write outputs.
    WritePPM(outdir + "/fit.ppm", colors, 5);
    FILE *lf = fopen((outdir + "/loss.txt").c_str(), "w");
    if (lf) {
        fprintf(lf, "initial %.9g\nfinal %.9g\n", loss0, lossN);
        fclose(lf);
    }
    {
        double M0[12] = {
            0.85, 0.15, 0.0, -0.05,
            0.05, 0.75, 0.0, -0.10,
            -0.25, 0.05, 1.05, 0.90 };
        FILE *pf = fopen((outdir + "/parameters.txt").c_str(), "w");
        if (pf) {
            fprintf(pf, "initial\n");
            for (int r = 0; r < 3; ++r)
                fprintf(pf, "%.9g %.9g %.9g %.9g\n", M0[4 * r], M0[4 * r + 1],
                        M0[4 * r + 2], M0[4 * r + 3]);
            fprintf(pf, "final\n");
            for (int r = 0; r < 3; ++r)
                fprintf(pf, "%.9g %.9g %.9g %.9g\n", M[4 * r], M[4 * r + 1],
                        M[4 * r + 2], M[4 * r + 3]);
            fclose(pf);
        }
    }

    printf("replay_fit: %d rays, loss %.6g -> %.6g\n", nRays, loss0, lossN);
    return 0;
}
