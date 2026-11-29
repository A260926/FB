/*
    pbrt source code Copyright(c) 1998-2012 Matt Pharr and Greg Humphreys.

    This file is part of pbrt.

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions are
    met:

    - Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.

    - Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS
    IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
    TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
    PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
    HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
    SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
    LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
    DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
    THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
    (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
    OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

 */

// integrators/replay.cpp*
#include "stdafx.h"
#include "integrators/replay.h"
#include "scene.h"
#include "intersection.h"
#include "primitive.h"
#include "material.h"
#include "shape.h"
#include "shapes/trianglemesh.h"
#include "materials/mirror.h"
#include "materials/matte.h"
#include "lights/point.h"
#include "texture.h"
#include "replaycapture.h"
#include <cmath>

namespace replay {

namespace {

static const double kPi = 3.14159265358979323846;
static const int kMaxLayers = 8;

// Small double-precision vector helpers -------------------------------------
inline void Zero3(double *v) { v[0] = v[1] = v[2] = 0.0; }
inline double Dot3(const double *a, const double *b) {
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
}
inline void Cross3(const double *a, const double *b, double *r) {
    double x = a[1]*b[2] - a[2]*b[1];
    double y = a[2]*b[0] - a[0]*b[2];
    double z = a[0]*b[1] - a[1]*b[0];
    r[0] = x; r[1] = y; r[2] = z;
}
inline double Length3(const double *v) { return sqrt(Dot3(v, v)); }
inline void Add3(double *a, const double *b) { a[0]+=b[0]; a[1]+=b[1]; a[2]+=b[2]; }
inline void Sub3(double *dst, const double *a, const double *b) { dst[0]=a[0]-b[0]; dst[1]=a[1]-b[1]; dst[2]=a[2]-b[2]; }
inline void Scale3(double *a, double s) { a[0]*=s; a[1]*=s; a[2]*=s; }
inline void Copy3(double *dst, const double *src) { dst[0]=src[0]; dst[1]=src[1]; dst[2]=src[2]; }
inline bool Finite3(const double *v) {
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

// Affine helpers: 3x4 row-major, last column is translation ----------------
inline void ApplyAffine(const double *m, const double *x, double *y) {
    y[0] = m[0]*x[0] + m[1]*x[1] + m[2]*x[2] + m[3];
    y[1] = m[4]*x[0] + m[5]*x[1] + m[6]*x[2] + m[7];
    y[2] = m[8]*x[0] + m[9]*x[1] + m[10]*x[2] + m[11];
}
// Transpose of the 3x3 linear part applied to a vector.
inline void ApplyAffineT(const double *m, const double *g, double *x) {
    x[0] = m[0]*g[0] + m[4]*g[1] + m[8]*g[2];
    x[1] = m[1]*g[0] + m[5]*g[1] + m[9]*g[2];
    x[2] = m[2]*g[0] + m[6]*g[1] + m[10]*g[2];
}
inline bool AffineFiniteInvertible(const double *m) {
    for (int i = 0; i < 12; ++i)
        if (!std::isfinite(m[i])) return false;
    double det = m[0]*(m[5]*m[10]-m[6]*m[9])
               - m[1]*(m[4]*m[10]-m[6]*m[8])
               + m[2]*(m[4]*m[9]-m[5]*m[8]);
    return std::isfinite(det) && det != 0.0;
}

struct LightInfo {
    double pos[3];
    double intensity[3];
};

struct DLight {
    double pos[3];
    double intensity[3];
    double vis;
};

// One recorded path vertex (a mirror or the terminal matte).
struct DBounce {
    // Source geometry (copied from the TriangleMesh at build time).
    double srcP[3][3];       // source vertex positions of the hit triangle
    int srcIdx[3];           // source vertex indices into the mesh's P array
    ParamId meshParam;       // registered mesh id, or -1 (constant)
    double meshO2W[12];      // the source mesh's fixed ObjectToWorld (3x4)

    // Instance chain, outermost first.
    int numLayers;
    ParamId layerParam[kMaxLayers];
    double layerMat[kMaxLayers][12]; // local-to-parent 3x4, row-major

    int kind;                // REPLAY_MATERIAL_MIRROR / _MATTE
    double Kr[3];
    double Kd[3];

    // Ray entering this bounce (unit), and the computed hit state.
    double o[3], d[3];
    double t;
    double P[3];             // hit point
    double V[3][3];          // world-space triangle vertices
    double n[3];             // unnormalized winding normal (V1-V0)x(V2-V0)
    double N[3];             // normalized winding normal
    double len;              // |n|

    std::vector<DLight> lights; // direct lighting terms, matte only
};

struct RayPath {
    std::vector<DBounce> bounces;
    int terminal;            // index of terminal matte bounce, or -1
    double color[3];
    RayPath() : terminal(-1) { Zero3(color); }
};

// Double-precision ray/triangle intersection, used for the differentiable
// model of the continuous hit quantities.  The discrete hit (which triangle,
// whether anything was hit) always comes from Scene::Intersect.
static bool IntersectTriangle(const double *o, const double *d,
                              const double V[3][3], double *tOut,
                              double *Pout, double *nOut, double *Nout,
                              double *lenOut) {
    double e1[3], e2[3];
    for (int i = 0; i < 3; ++i) { e1[i] = V[1][i] - V[0][i]; e2[i] = V[2][i] - V[0][i]; }
    double pvec[3], qvec[3], tvec[3];
    Cross3(d, e2, pvec);
    double det = Dot3(e1, pvec);
    if (det == 0.0) return false;
    double invDet = 1.0 / det;
    for (int i = 0; i < 3; ++i) tvec[i] = o[i] - V[0][i];
    double b1 = Dot3(tvec, pvec) * invDet;
    Cross3(tvec, e1, qvec);
    double b2 = Dot3(d, qvec) * invDet;
    double t = Dot3(e2, qvec) * invDet;
    if (!std::isfinite(t) || b1 < -1e-5 || b2 < -1e-5 || b1 + b2 > 1.0 + 1e-5)
        return false;
    Pout[0] = o[0] + t*d[0];
    Pout[1] = o[1] + t*d[1];
    Pout[2] = o[2] + t*d[2];
    Cross3(e1, e2, nOut);
    double len = Length3(nOut);
    if (!(len > 0.0) || !std::isfinite(len)) return false;
    Nout[0] = nOut[0]/len; Nout[1] = nOut[1]/len; Nout[2] = nOut[2]/len;
    *tOut = t;
    *lenOut = len;
    return true;
}

// Forward reflection direction: d - 2 (d.N) N, renormalized.
static void ReflectDir(const double *d, const double *N, double *out) {
    double c = Dot3(d, N);
    double w[3] = { d[0] - 2*c*N[0], d[1] - 2*c*N[1], d[2] - 2*c*N[2] };
    double s = Length3(w);
    if (s > 0.0) { out[0]=w[0]/s; out[1]=w[1]/s; out[2]=w[2]/s; }
    else Copy3(out, d);
}

} // anonymous namespace

// ---------------------------------------------------------------------------
// Gradients
// ---------------------------------------------------------------------------
void Gradients::Clear() {
    meshVertex.clear();
    instanceMatrix.clear();
}

void Gradients::AddMeshVertex(ParamId id, int vertex, const double xyz[3]) {
    std::vector<double> &g = meshVertex[id];
    int need = 3 * (vertex + 1);
    if (int(g.size()) < need) g.resize(need, 0.0);
    g[3*vertex+0] += xyz[0];
    g[3*vertex+1] += xyz[1];
    g[3*vertex+2] += xyz[2];
}

void Gradients::AddInstanceMatrix(ParamId id, const double m[12]) {
    std::vector<double> &g = instanceMatrix[id];
    if (g.size() != 12) g.assign(12, 0.0);
    for (int i = 0; i < 12; ++i) g[i] += m[i];
}

void Gradients::GetMeshVertex(ParamId id, int vertex, double xyz[3]) const {
    xyz[0] = xyz[1] = xyz[2] = 0.0;
    std::map<ParamId, std::vector<double> >::const_iterator it =
        meshVertex.find(id);
    if (it == meshVertex.end()) return;
    int base = 3 * vertex;
    if (int(it->second.size()) <= base + 2) return;
    xyz[0] = it->second[base+0];
    xyz[1] = it->second[base+1];
    xyz[2] = it->second[base+2];
}

void Gradients::Add(const Gradients &other) {
    for (std::map<ParamId, std::vector<double> >::const_iterator it =
             other.meshVertex.begin(); it != other.meshVertex.end(); ++it) {
        std::vector<double> &g = meshVertex[it->first];
        if (g.size() < it->second.size()) g.resize(it->second.size(), 0.0);
        for (size_t i = 0; i < it->second.size(); ++i) g[i] += it->second[i];
    }
    for (std::map<ParamId, std::vector<double> >::const_iterator it =
             other.instanceMatrix.begin(); it != other.instanceMatrix.end(); ++it) {
        std::vector<double> &g = instanceMatrix[it->first];
        if (g.size() != 12) g.assign(12, 0.0);
        for (int i = 0; i < 12; ++i) g[i] += it->second[i];
    }
}

// ---------------------------------------------------------------------------
// Record
// ---------------------------------------------------------------------------
struct ReplayRecordImpl {
    std::vector<RayPath> rays;
    std::vector<MeshParam> meshes;
    // Per registered mesh: source vertices, owning copies so the record is
    // self-contained and independent of the original TriangleMesh lifetime.
    std::map<ParamId, std::vector<Point> > meshSource;
};

ReplayRecord::ReplayRecord() { impl = new ReplayRecordImpl; }
ReplayRecord::~ReplayRecord() { delete impl; }
ReplayRecord::ReplayRecord(const ReplayRecord &other) {
    impl = new ReplayRecordImpl(*other.impl);
}
ReplayRecord &ReplayRecord::operator=(const ReplayRecord &other) {
    if (this != &other) *impl = *other.impl;
    return *this;
}

int ReplayRecord::NumRays() const { return int(impl->rays.size()); }

void ReplayRecord::GetColor(int ray, float rgb[3]) const {
    const RayPath &p = impl->rays[ray];
    rgb[0] = float(p.color[0]);
    rgb[1] = float(p.color[1]);
    rgb[2] = float(p.color[2]);
}

bool ReplayRecord::GetTerminalPoint(int ray, Point *p) const {
    const RayPath &path = impl->rays[ray];
    if (path.terminal < 0) return false;
    const DBounce &b = path.bounces[path.terminal];
    if (p) *p = Point(float(b.P[0]), float(b.P[1]), float(b.P[2]));
    return true;
}

const std::vector<MeshParam> &ReplayRecord::Meshes() const {
    return impl->meshes;
}

// Forward-mode-free reverse of one recorded bounce's geometry: given adjoints
// of P and N (and of the outgoing reflected direction, for mirrors), produce
// adjoints of the entering ray (o,d), of the callers' vertex adjoints, and
// accumulate parameter gradients through the affine instance chain.
namespace {

// VJP of n = Cross(V1-V0, V2-V0).
static void CrossNormalVJP(const double *gn, double gV[3][3],
                           const double V[3][3]) {
    double a[3], b[3], ga[3], gb[3];
    for (int i = 0; i < 3; ++i) { a[i] = V[1][i] - V[0][i]; b[i] = V[2][i] - V[0][i]; }
    Cross3(b, gn, ga);
    Cross3(gn, a, gb);
    for (int i = 0; i < 3; ++i) {
        gV[1][i] += ga[i];
        gV[0][i] -= ga[i];
        gV[2][i] += gb[i];
        gV[0][i] -= gb[i];
    }
}

// VJP of N = n / |n|.
static void NormalizeVJP(const double *gN, const double *N, double len,
                         double *gn) {
    double d = Dot3(gN, N);
    for (int i = 0; i < 3; ++i)
        gn[i] = (gN[i] - d*N[i]) / len;
}

// VJP of the reflected direction w = d - 2(d.N)N, then w/|w|.
// gdnext is the adjoint of the normalized output.  Returns adjoints of d
// (gd) and adds the adjoint of N into gN.
static void ReflectVJP(const double *d, const double *N, const double *gdnext,
                       double *gd, double *gN) {
    // Forward value of w and the normalized direction.
    double c = Dot3(d, N);
    double w[3] = { d[0] - 2*c*N[0], d[1] - 2*c*N[1], d[2] - 2*c*N[2] };
    double s = Length3(w);
    double nrm[3];
    if (s > 0.0) { nrm[0]=w[0]/s; nrm[1]=w[1]/s; nrm[2]=w[2]/s; }
    else Copy3(nrm, d);
    // VJP of normalize: gw = (gdnext - (gdnext.nrm) nrm)/s
    double dot = Dot3(gdnext, nrm);
    double gw[3] = { (gdnext[0] - dot*nrm[0])/s,
                     (gdnext[1] - dot*nrm[1])/s,
                     (gdnext[2] - dot*nrm[2])/s };
    // VJP of w = d - 2 c N with c = d.N.
    //   dw_j/dd_i = delta_ij - 2 N_i N_j
    //   dw_j/dN_i = -2 d_i N_j - 2 c delta_ij
    double gwN = Dot3(gw, N);
    for (int i = 0; i < 3; ++i) {
        gd[i] += gw[i] - 2.0*gwN*N[i];
        gN[i] += -2.0*(c*gw[i] + gwN*d[i]);
    }
}

// Accumulate the adjoint of one instance's 3x4 local-to-parent matrix, then
// return the adjoint of the point fed into it.
static void InstanceVJP(const double *m, const double gy[3],
                        const double xin[3], double gx[3], double gm[12]) {
    // gA[r][c] = gy[r] xin[c]; gt[r] = gy[r]; gx = A^T gy.
    ApplyAffineT(m, gy, gx);
    for (int r = 0; r < 3; ++r) {
        gm[r*4+0] = gy[r]*xin[0];
        gm[r*4+1] = gy[r]*xin[1];
        gm[r*4+2] = gy[r]*xin[2];
        gm[r*4+3] = gy[r];
    }
}

} // anonymous namespace

Gradients ReplayRecord::Reverse(const float *g) const {
    Gradients out;
    const std::vector<RayPath> &rays = impl->rays;
    for (int ri = 0; ri < int(rays.size()); ++ri) {
        const RayPath &path = rays[ri];
        if (path.terminal < 0) continue;
        const DBounce &term = path.bounces[path.terminal];

        // Per-channel constant weight at the terminal matte.
        double throughput[3] = { 1.0, 1.0, 1.0 };
        for (int k = 0; k < path.terminal; ++k) {
            const double *kr = path.bounces[k].Kr;
            throughput[0] *= kr[0];
            throughput[1] *= kr[1];
            throughput[2] *= kr[2];
        }
        double scale[3];
        for (int c = 0; c < 3; ++c)
            scale[c] = double(g[3*ri + c]) * throughput[c] * term.Kd[c] / kPi;

        // Adjoints of the terminal hit point and normal from direct lighting.
        double gP[3] = {0,0,0}, gN[3] = {0,0,0};
        for (size_t li = 0; li < term.lights.size(); ++li) {
            const DLight &L = term.lights[li];
            if (!(L.vis > 0.0)) continue;
            double D[3]; for (int i=0;i<3;++i) D[i] = L.pos[i] - term.P[i];
            double r2 = Dot3(D, D);
            if (!(r2 > 0.0)) continue;
            double r = sqrt(r2);
            double Lhat[3] = { D[0]/r, D[1]/r, D[2]/r };
            double c = Dot3(term.N, Lhat);
            if (!(c > 0.0)) continue;
            double gG = 0.0;
            for (int ch = 0; ch < 3; ++ch) gG += scale[ch] * L.intensity[ch];
            if (gG == 0.0) continue;
            gG *= L.vis;
            // dG/dP = -(1/r^3)(I - Lhat Lhat^T) N + (2c/r^3) Lhat
            double projN[3] = {
                term.N[0] - Lhat[0]*c,
                term.N[1] - Lhat[1]*c,
                term.N[2] - Lhat[2]*c };
            double invR3 = 1.0/(r2*r);
            for (int i = 0; i < 3; ++i)
                gP[i] += gG * ( -projN[i]*invR3 + 2.0*c*Lhat[i]*invR3 );
            // dG/dN = (1/r^2) Lhat
            for (int i = 0; i < 3; ++i)
                gN[i] += gG * Lhat[i] / r2;
        }

        double gdnext[3] = {0,0,0};
        for (int k = path.terminal; k >= 0; --k) {
            const DBounce &b = path.bounces[k];
            double gd_k[3] = {0,0,0};
            if (k < path.terminal) {
                // Mirror bounce: propagate the outgoing-direction adjoint.
                double gNadd[3] = {0,0,0};
                ReflectVJP(b.d, b.N, gdnext, gd_k, gNadd);
                Add3(gN, gNadd);
            }

            // P = o + t d.
            double gt = Dot3(gP, b.d);
            double gd[3], go[3];
            for (int i = 0; i < 3; ++i) {
                gd[i] = gd_k[i] + b.t * gP[i];
                go[i] = gP[i];
            }

            // Intersection t = ((V0-o).n) / (d.n), n = (V1-V0)x(V2-V0).
            double u[3], invDenom;
            for (int i = 0; i < 3; ++i) u[i] = b.V[0][i] - b.o[i];
            double denom = Dot3(b.d, b.n);
            invDenom = 1.0/denom;
            double gu[3], gv[3], gw[3];
            for (int i = 0; i < 3; ++i) {
                gu[i] = gt * invDenom * b.n[i];
                gv[i] = gt * (-b.t * invDenom) * b.n[i];
                gw[i] = gt * (u[i] - b.t*b.d[i]) * invDenom;
            }
            for (int i = 0; i < 3; ++i) {
                go[i] -= gu[i];
                gd[i] += gv[i];
            }

            // Normalize(n) adjoint folded into the same cross VJP.
            double gnorm[3];
            NormalizeVJP(gN, b.N, b.len, gnorm);
            for (int i = 0; i < 3; ++i) gw[i] += gnorm[i];

            double gV[3][3];
            Zero3(gV[0]); Zero3(gV[1]); Zero3(gV[2]);
            CrossNormalVJP(gw, gV, b.V);
            // u = V0 - o, so gu also flows into vertex 0.
            for (int i = 0; i < 3; ++i)
                gV[0][i] += gu[i];

            // Push vertex adjoints back through the affine instance chain.
            for (int vi = 0; vi < 3; ++vi) {
                double gcur[3];
                Copy3(gcur, gV[vi]);
                // Reconstruct the forward intermediates for this vertex.
                double ys[kMaxLayers + 1][3];
                ApplyAffine(b.meshO2W, b.srcP[vi], ys[0]);
                for (int step = 1; step <= b.numLayers; ++step) {
                    int jj = b.numLayers - step; // innermost first
                    ApplyAffine(b.layerMat[jj], ys[step-1], ys[step]);
                }
                for (int step = b.numLayers; step >= 1; --step) {
                    int jj = b.numLayers - step; // outermost first here
                    const double *m = b.layerMat[jj];
                    const double *xin = ys[step-1];
                    double gm[12], gx[3];
                    InstanceVJP(m, gcur, xin, gx, gm);
                    if (b.layerParam[jj] >= 0)
                        out.AddInstanceMatrix(b.layerParam[jj], gm);
                    Copy3(gcur, gx);
                }
                // Remaining adjoint is w.r.t. mesh ObjectToWorld applied to P.
                double gx[3];
                ApplyAffineT(b.meshO2W, gcur, gx);
                if (b.meshParam >= 0)
                    out.AddMeshVertex(b.meshParam, b.srcIdx[vi], gx);
            }

            if (k > 0) {
                Copy3(gP, go);
                Copy3(gdnext, gd);
                Zero3(gN);
            } else {
                // First bounce: the entering ray is a fixed constant.
                Zero3(gdnext);
            }
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// Builder
// ---------------------------------------------------------------------------
struct ReplayBuilder::Impl {
    const Scene *scene;
    int maxBounces;
    std::map<const Shape *, ParamId> meshIds;
    std::map<const Shape *, const TriangleMesh *> meshSources;
    std::map<const Primitive *, ParamId> instIds;
    std::vector<LightInfo> lights;
    std::vector<Point> rayOrigins;
    std::vector<Vector> rayDirs;
};

ReplayBuilder::ReplayBuilder(const Scene *scene, int maxMirrorBounces) {
    impl = new Impl;
    impl->scene = scene;
    impl->maxBounces = maxMirrorBounces < 0 ? 0 : maxMirrorBounces;
}

ReplayBuilder::~ReplayBuilder() { delete impl; }

void ReplayBuilder::SetError(const std::string &msg) { error = msg; }

bool ReplayBuilder::AddMesh(const Shape *mesh, ParamId id) {
    const TriangleMesh *tm = dynamic_cast<const TriangleMesh *>(mesh);
    if (!tm) { SetError("replay: registered shape is not a TriangleMesh"); return false; }
    float det;
    if (!tm->GetReplayAffine(&det)) {
        SetError("replay: TriangleMesh has a non-affine or non-invertible ObjectToWorld");
        return false;
    }
    if (!tm->ReplaySourcePositions() || !tm->NumReplayTriangles()) {
        SetError("replay: TriangleMesh has no source geometry");
        return false;
    }
    impl->meshIds[mesh] = id;
    impl->meshSources[mesh] = tm;
    return true;
}

bool ReplayBuilder::AddInstance(const Primitive *instance, ParamId id) {
    const TransformedPrimitive *tp =
        dynamic_cast<const TransformedPrimitive *>(instance);
    if (!tp) { SetError("replay: registered primitive is not a TransformedPrimitive"); return false; }
    if (!tp->IsReplayStatic()) {
        SetError("replay: animated (motion) instance transforms are not supported");
        return false;
    }
    Transform l2p = tp->GetReplayInstanceTransform();
    const Matrix4x4 &m = l2p.GetMatrix();
    if (m.m[3][0] != 0.f || m.m[3][1] != 0.f || m.m[3][2] != 0.f || m.m[3][3] != 1.f) {
        SetError("replay: instance transform is not affine");
        return false;
    }
    double dm[12] = {
        m.m[0][0], m.m[0][1], m.m[0][2], m.m[0][3],
        m.m[1][0], m.m[1][1], m.m[1][2], m.m[1][3],
        m.m[2][0], m.m[2][1], m.m[2][2], m.m[2][3] };
    if (!AffineFiniteInvertible(dm)) {
        SetError("replay: instance transform is not finite and invertible");
        return false;
    }
    impl->instIds[instance] = id;
    return true;
}


bool ReplayBuilder::SetRays(const Point *origins, const Vector *directions,
                            int count) {
    impl->rayOrigins.clear();
    impl->rayDirs.clear();
    for (int i = 0; i < count; ++i) {
        const Point &o = origins[i];
        const Vector &d = directions[i];
        if (!std::isfinite(o.x) || !std::isfinite(o.y) || !std::isfinite(o.z) ||
            !std::isfinite(d.x) || !std::isfinite(d.y) || !std::isfinite(d.z) ||
            d.LengthSquared() == 0.f) {
            SetError("replay: rays must be finite with non-zero direction");
            return false;
        }
        Vector dn = Normalize(d);
        impl->rayOrigins.push_back(o);
        impl->rayDirs.push_back(dn);
    }
    return true;
}

namespace {

// Validate a local-to-parent transform: affine, finite, invertible.
static bool TransformToAffine(const Transform &t, double m[12]) {
    const Matrix4x4 &mat = t.GetMatrix();
    if (mat.m[3][0] != 0.f || mat.m[3][1] != 0.f || mat.m[3][2] != 0.f ||
        mat.m[3][3] != 1.f)
        return false;
    m[0]=mat.m[0][0]; m[1]=mat.m[0][1]; m[2]=mat.m[0][2]; m[3]=mat.m[0][3];
    m[4]=mat.m[1][0]; m[5]=mat.m[1][1]; m[6]=mat.m[1][2]; m[7]=mat.m[1][3];
    m[8]=mat.m[2][0]; m[9]=mat.m[2][1]; m[10]=mat.m[2][2]; m[11]=mat.m[2][3];
    return AffineFiniteInvertible(m);
}

static void SpectrumToRGB(const Spectrum &s, double rgb[3]) {
    float f[3];
    s.ToRGB(f);
    rgb[0] = f[0]; rgb[1] = f[1]; rgb[2] = f[2];
}

} // anonymous namespace

bool ReplayBuilder::Build(ReplayRecord *record) {
    error.clear();
    const Scene *scene = impl->scene;
    if (!scene) { SetError("replay: null scene"); return false; }

    // Only point lights are supported.
    impl->lights.clear();
    for (size_t i = 0; i < scene->lights.size(); ++i) {
        const PointLight *pl = dynamic_cast<const PointLight *>(scene->lights[i]);
        if (!pl) {
            SetError("replay: only PointLight sources are supported");
            return false;
        }
        LightInfo li;
        Point p = pl->GetReplayPosition();
        li.pos[0]=p.x; li.pos[1]=p.y; li.pos[2]=p.z;
        SpectrumToRGB(pl->GetReplayIntensity(), li.intensity);
        impl->lights.push_back(li);
    }

    record->impl->rays.clear();
    record->impl->rays.reserve(impl->rayOrigins.size());
    record->impl->meshes.clear();
    record->impl->meshSource.clear();
    for (std::map<const Shape *, ParamId>::const_iterator it = impl->meshIds.begin();
         it != impl->meshIds.end(); ++it) {
        const TriangleMesh *tm = impl->meshSources[it->first];
        ParamId id = it->second;
        MeshParam mp;
        mp.id = id;
        mp.triangleCount = tm->NumReplayTriangles();
        mp.vertexCount = tm->NumReplayVertices();
        std::vector<Point> &src = record->impl->meshSource[id];
        src.assign(tm->ReplaySourcePositions(),
                   tm->ReplaySourcePositions() + mp.vertexCount);
        record->impl->meshes.push_back(mp);
    }

    for (size_t ri = 0; ri < impl->rayOrigins.size(); ++ri) {
        RayPath path;
        double o[3] = { impl->rayOrigins[ri].x, impl->rayOrigins[ri].y,
                        impl->rayOrigins[ri].z };
        Vector dv = Normalize(impl->rayDirs[ri]);
        double d[3] = { dv.x, dv.y, dv.z };
        double throughput[3] = { 1.0, 1.0, 1.0 };
        float mint = 0.f;
        int bounces = 0;
        bool terminate = false;

        while (!terminate) {
            Ray ray(Point(float(o[0]), float(o[1]), float(o[2])),
                    Vector(float(d[0]), float(d[1]), float(d[2])), mint);
            Intersection isect;
            gReplayCapture.Reset();
            gReplayCapture.active = true;
            bool hit = scene->Intersect(ray, &isect);
            gReplayCapture.active = false;
            if (!hit) { terminate = true; break; }

            // Material support.
            const Material *mat = isect.primitive
                ? isect.primitive->GetReplayMaterial() : NULL;
            if (!mat) {
                SetError("replay: hit an unsupported primitive (no material)");
                return false;
            }
            ReplayMaterialKind kind = REPLAY_MATERIAL_UNSUPPORTED;
            Spectrum kr(0.f), kd(0.f);
            bool hasBump = false;
            if (!mat->GetReplayParameters(&kind, &kr, &kd, &hasBump) || hasBump) {
                SetError("replay: unsupported material (needs constant, untextured "
                         "mirror Kr or matte Kd with sigma=0, and no bump map)");
                return false;
            }
            if (kind != REPLAY_MATERIAL_MIRROR && kind != REPLAY_MATERIAL_MATTE) {
                SetError("replay: unsupported material kind");
                return false;
            }
            if (isect.primitive->GetAreaLight() != NULL) {
                SetError("replay: area light on geometry is not supported");
                return false;
            }

            // Source geometry.
            const Shape *mesh = gReplayCapture.meshShape;
            const TriangleMesh *tm = dynamic_cast<const TriangleMesh *>(mesh);
            if (!tm || gReplayCapture.triangleIndex < 0) {
                SetError("replay: hit an unsupported primitive (not a TriangleMesh)");
                return false;
            }
            const Point *src = tm->ReplaySourcePositions();
            float mdet;
            if (!tm->GetReplayAffine(&mdet)) {
                SetError("replay: TriangleMesh ObjectToWorld is not an invertible affine");
                return false;
            }
            if (gReplayCapture.alphaTexture) {
                SetError("replay: alpha-textured triangle meshes are not supported");
                return false;
            }

            DBounce b;
            b.numLayers = gReplayCapture.numInstances;
            if (b.numLayers > kMaxLayers) {
                SetError("replay: too many nested instance layers");
                return false;
            }
            // Use the source-mesh triangle index captured at the geometric
            // hit.  This is robust to BVH leaf reordering: it indexes the
            // original mesh's triangle list, whose vertices are stable.
            int meshTri = gReplayCapture.triangleIndex;
            const int *vindex = tm->ReplayTriangleVertices(meshTri);
            for (int k = 0; k < 3; ++k) {
                b.srcIdx[k] = vindex[k];
                b.srcP[k][0] = src[vindex[k]].x;
                b.srcP[k][1] = src[vindex[k]].y;
                b.srcP[k][2] = src[vindex[k]].z;
            }
            std::map<const Shape *, ParamId>::const_iterator mit =
                impl->meshIds.find(mesh);
            b.meshParam = (mit == impl->meshIds.end()) ? -1 : mit->second;
            {
                double am[12];
                if (!TransformToAffine(*tm->ReplayObjectToWorld(), am)) {
                    SetError("replay: TriangleMesh ObjectToWorld is not affine");
                    return false;
                }
                for (int i = 0; i < 12; ++i) b.meshO2W[i] = am[i];
            }

            // Instance chain, outermost first; validate & resolve params.
            for (int k = 0; k < b.numLayers; ++k) {
                const Primitive *ip = gReplayCapture.instancePrims[k];
                if (!ip) { SetError("replay: missing instance provenance"); return false; }
                const TransformedPrimitive *tp =
                    dynamic_cast<const TransformedPrimitive *>(ip);
                if (!tp || !tp->IsReplayStatic()) {
                    SetError("replay: animated instance transforms are not supported");
                    return false;
                }
                if (!TransformToAffine(gReplayCapture.instanceToWorld[k],
                                       b.layerMat[k])) {
                    SetError("replay: instance transform is not an invertible affine");
                    return false;
                }
                std::map<const Primitive *, ParamId>::const_iterator iit =
                    impl->instIds.find(ip);
                b.layerParam[k] = (iit == impl->instIds.end()) ? -1 : iit->second;
            }

            // World-space vertices.
            for (int k = 0; k < 3; ++k) {
                double y[kMaxLayers + 1][3];
                ApplyAffine(b.meshO2W, b.srcP[k], y[0]);
                for (int step = 1; step <= b.numLayers; ++step) {
                    int jj = b.numLayers - step;
                    ApplyAffine(b.layerMat[jj], y[step-1], y[step]);
                }
                Copy3(b.V[k], y[b.numLayers]);
            }
            Copy3(b.o, o); Copy3(b.d, d);
            double Ptmp[3];
            if (!IntersectTriangle(b.o, b.d, b.V, &b.t, Ptmp, b.n, b.N, &b.len)) {
                SetError("replay: degenerate or inconsistent triangle hit");
                return false;
            }
            Copy3(b.P, Ptmp);

            SpectrumToRGB(kr, b.Kr);
            SpectrumToRGB(kd, b.Kd);
            for (int c = 0; c < 3; ++c) {
                if (b.Kr[c] < 0.0) b.Kr[c] = 0.0;
                if (b.Kd[c] < 0.0) b.Kd[c] = 0.0;
            }
            b.kind = kind;

            float eps = isect.rayEpsilon;

            if (kind == REPLAY_MATERIAL_MIRROR) {
                if (bounces + 1 > impl->maxBounces) {
                    // Exceeded the mirror budget: black, path ends.
                    terminate = true;
                    break;
                }
                for (int c = 0; c < 3; ++c) throughput[c] *= b.Kr[c];
                double dnext[3];
                ReflectDir(b.d, b.N, dnext);
                path.bounces.push_back(b);
                ++bounces;
                Copy3(o, b.P);
                Copy3(d, dnext);
                mint = eps;
                continue;
            }

            // Matte: direct lighting from all point lights.
            double P[3];
            P[0] = b.o[0] + b.t*b.d[0];
            P[1] = b.o[1] + b.t*b.d[1];
            P[2] = b.o[2] + b.t*b.d[2];
            double sum[3] = {0,0,0};
            for (size_t li = 0; li < impl->lights.size(); ++li) {
                const LightInfo &L = impl->lights[li];
                double D[3] = { L.pos[0]-P[0], L.pos[1]-P[1], L.pos[2]-P[2] };
                double r2 = Dot3(D, D);
                if (!(r2 > 0.0)) continue;
                double r = sqrt(r2);
                double Lhat[3] = { D[0]/r, D[1]/r, D[2]/r };
                double c = Dot3(b.N, Lhat);
                if (!(c > 0.0)) continue;
                // Shadow ray through the ordinary Scene::IntersectP.
                Ray shadow(Point(float(P[0]), float(P[1]), float(P[2])),
                           Vector(float(Lhat[0]), float(Lhat[1]), float(Lhat[2])),
                           eps, float(r));
                bool occluded = scene->IntersectP(shadow);
                DLight dl;
                Copy3(dl.pos, L.pos);
                Copy3(dl.intensity, L.intensity);
                dl.vis = occluded ? 0.0 : 1.0;
                b.lights.push_back(dl);
                if (occluded) continue;
                double G = c / r2;
                for (int ch = 0; ch < 3; ++ch)
                    sum[ch] += L.intensity[ch] * G;
            }
            for (int c = 0; c < 3; ++c)
                path.color[c] = throughput[c] * (b.Kd[c] / kPi) * sum[c];
            path.terminal = int(path.bounces.size());
            path.bounces.push_back(b);
            terminate = true;
        }
        record->impl->rays.push_back(path);
    }
    return true;
}

} // namespace replay
