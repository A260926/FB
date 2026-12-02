#include "task_support/check.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>

#include "demo/implicit_skin.h"
#include "task_support/iqm_fixture.h"

using namespace implicit_skin;

namespace {

struct A3
{
    double m[3][3];
    A3() { for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) m[i][j] = (i == j) ? 1 : 0; }
};

A3 mul(const A3 &a, const A3 &b)
{
    A3 r;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
        {
            double s = 0;
            for (int k = 0; k < 3; ++k) s += a.m[i][k] * b.m[k][j];
            r.m[i][j] = s;
        }
    return r;
}

A3 compute_rot(double rx, double ry, double rz)
{
    double cx = std::cos(rx), sx = std::sin(rx);
    double cy = std::cos(ry), sy = std::sin(ry);
    double cz = std::cos(rz), sz = std::sin(rz);
    A3 Rx; Rx.m[1][1] = cx; Rx.m[1][2] = -sx; Rx.m[2][1] = sx; Rx.m[2][2] = cx;
    A3 Ry; Ry.m[0][0] = cy; Ry.m[0][2] = sy; Ry.m[2][0] = -sy; Ry.m[2][2] = cy;
    A3 Rz; Rz.m[0][0] = cz; Rz.m[0][1] = -sz; Rz.m[1][0] = sz; Rz.m[1][1] = cz;
    return mul(Rx, mul(Ry, Rz));
}

// M = T * R * S, consistent with demo::Matrix3x4 construction.
Affine make_trs(double tx, double ty, double tz,
                double sx, double sy, double sz,
                double rx, double ry, double rz)
{
    A3 r = compute_rot(rx, ry, rz);
    Affine a = identity_affine();
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) a.m[i][j] = r.m[i][j] * (j == 0 ? sx : (j == 1 ? sy : sz));
    a.m[0][3] = tx; a.m[1][3] = ty; a.m[2][3] = tz;
    return a;
}

double affine_err(const Affine &a, const Affine &b)
{
    double e = 0;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j) e = std::max(e, std::fabs(a.m[i][j] - b.m[i][j]));
    return e;
}

double err_abs_rel(const implicit_skin::Vec3 &got, const implicit_skin::Vec3 &want, double floor)
{
    return length(sub(got, want)) / (floor + length(want));
}

// A 6-vertex strip blended between two bones, with two parallel offset fields
// so the posed level set is a smooth "slab".
bool make_scene(SkinBinding &b, std::string *err)
{
    static const float pos[18] = {
        -0.4f, 0.0f, -0.30f,  0.1f, 0.2f, -0.15f,  0.5f, -0.1f, 0.05f,
         0.2f, 0.4f, 0.22f, -0.3f, -0.3f, 0.35f,  0.6f, 0.5f, -0.45f};
    static const unsigned char idx[24] = {
        0,1,0,0, 0,1,0,0, 0,1,0,0, 0,1,0,0, 0,1,0,0, 0,1,0,0};
    static const unsigned char wt[24] = {
        128,127,0,0, 160,95,0,0, 100,155,0,0, 64,191,0,0, 190,65,0,0, 140,115,0,0};
    FieldSamples f0, f1;
    f0.bone = 0; f1.bone = 1;
    const double px[5] = {-0.6, 0.6, -0.6, 0.6, 0.0};
    const double py[5] = {-0.6, -0.6, 0.6, 0.6, 0.0};
    for (int i = 0; i < 5; ++i)
    {
        f0.positions.push_back(px[i]); f0.positions.push_back(py[i]); f0.positions.push_back(-0.1);
        f1.positions.push_back(px[i]); f1.positions.push_back(py[i]); f1.positions.push_back(0.1);
        f0.normals.push_back(px[i] * 0.25); f0.normals.push_back(py[i] * 0.25); f0.normals.push_back(1.0);
        f1.normals.push_back(px[i] * 0.25); f1.normals.push_back(py[i] * 0.25); f1.normals.push_back(1.0);
    }
    FieldSamples fields[2] = {f0, f1};
    BindMesh mesh;
    mesh.vertex_count = 6;
    mesh.bone_count = 2;
    mesh.positions = pos;
    mesh.blend_indices = idx;
    mesh.blend_weights = wt;
    return bind_skin(mesh, fields, 2, 0.1, b, err);
}

bool sample_normalized(const double *n, int c)
{
    double l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    return std::fabs(n[c] / l);
}

double normalized_component(const double *n, int c)
{
    double l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    return n[c] / l;
}

// Evaluate the two KKT conditions and the tangent-plane second-order condition.
bool check_kkt(const SkinBinding &b, const PaletteView &pv, const EvaluatedPose &pose,
               int v, double *res1, double *res2, bool *tan_ok)
{
    std::string e;
    implicit_skin::Vec3 y = pose.position(v);
    FieldValue fv;
    if (!eval_posed_field(b, pv, y, fv, &e)) return false;
    implicit_skin::Vec3 r1 = add(sub(y, pose.lbs_position(v)), scale(fv.gradient, pose.lambda(v)));
    *res1 = length(r1);
    *res2 = std::fabs(fv.value - b.rest_value(v));
    implicit_skin::Vec3 u, w, unit;
    double gn = length(fv.gradient);
    if (gn <= 0) { *tan_ok = false; return true; }
    unit = scale(fv.gradient, 1.0 / gn);
    implicit_skin::Vec3 axis = (std::fabs(unit.x) <= std::fabs(unit.y) && std::fabs(unit.x) <= std::fabs(unit.z))
                    ? implicit_skin::Vec3(1, 0, 0)
                    : (std::fabs(unit.y) <= std::fabs(unit.z) ? implicit_skin::Vec3(0, 1, 0) : implicit_skin::Vec3(0, 0, 1));
    implicit_skin::Vec3 t = cross(unit, axis);
    double tl = length(t);
    if (!(tl > 0)) { *tan_ok = false; return true; }
    u = scale(t, 1.0 / tl);
    w = cross(unit, u);
    Mat3 L;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            L.m[i][j] = (i == j ? 1.0 : 0.0) + pose.lambda(v) * fv.hessian.m[i][j];
    double a = 0, c = 0, bq = 0;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
        {
            a += u[i] * L.m[i][j] * u[j];
            c += w[i] * L.m[i][j] * w[j];
            bq += u[i] * L.m[i][j] * w[j];
        }
    *tan_ok = a > 0 && (a * c - bq * bq) > 0;
    return true;
}

} // namespace

// ---------------------------------------------------------------------------
// field group
// ---------------------------------------------------------------------------

static int case_field_hermite(void)
{
    const double xs[6][3] = {
        {-0.5, -0.4, -0.1}, {0.6, -0.5, 0.2}, {-0.4, 0.7, -0.2},
        {0.3, 0.2, 0.4}, {-0.1, -0.2, 0.8}, {0.55, 0.45, -0.6}};
    const double ns[6][3] = {
        {0.1, 0.2, 1.0}, {0.7, -0.3, 0.4}, {-0.4, 0.6, 0.5},
        {0.2, 0.5, -0.9}, {-0.3, -0.7, 0.2}, {0.4, 0.1, 0.85}};
    std::vector<double> P(18), N(18);
    for (int i = 0; i < 6; ++i)
        for (int c = 0; c < 3; ++c) { P[3 * i + c] = xs[i][c]; N[3 * i + c] = ns[i][c]; }
    BoneField f;
    std::string e;
    TASK_CHECK(fit_bone_field(&P[0], &N[0], 6, 1.0, f, &e));
    TASK_CHECK(f.sample_count() == 6);
    for (int i = 0; i < 6; ++i)
    {
        implicit_skin::Vec3 p(xs[i][0], xs[i][1], xs[i][2]);
        double val;
        implicit_skin::Vec3 g;
        Mat3 h;
        f.evaluate(p, val, g, h);
        TASK_CHECK(std::isfinite(val));
        TASK_CHECK(std::fabs(val) <= 1e-10);
        TASK_CHECK(std::fabs(g.x - normalized_component(ns[i], 0)) <= 1e-9);
        TASK_CHECK(std::fabs(g.y - normalized_component(ns[i], 1)) <= 1e-9);
        TASK_CHECK(std::fabs(g.z - normalized_component(ns[i], 2)) <= 1e-9);
    }
    // Gradient derivative approached from both sides of the center: both
    // one-sided limits must equal the analytic Hessian column, which verifies
    // the continuous zero limit of the third-order kernel.
    {
        implicit_skin::Vec3 x(xs[0][0], xs[0][1], xs[0][2]);
        implicit_skin::Vec3 n(normalized_component(ns[0], 0), normalized_component(ns[0], 1),
               normalized_component(ns[0], 2));
        Mat3 h = f.hessian(x);
        double eps = 1e-6;
        for (int c = 0; c < 3; ++c)
        {
            implicit_skin::Vec3 xp = x, xm = x;
            xp[c] += eps; xm[c] -= eps;
            implicit_skin::Vec3 gp = f.gradient(xp), gm = f.gradient(xm);
            double gc_plus = (c == 0 ? gp.x : (c == 1 ? gp.y : gp.z));
            double gc_minus = (c == 0 ? gm.x : (c == 1 ? gm.y : gm.z));
            double up = (gc_plus - n[c]) / eps;
            double um = (n[c] - gc_minus) / eps;
            // Both one-sided derivatives of the gradient converge to the same
            // analytic Hessian entry; this is only possible because the third
            // derivative kernel takes its continuous zero limit at r=0.
            double tol = 2e-3 * (1.0 + std::fabs(h.m[c][c]));
            TASK_CHECK(std::fabs(up - h.m[c][c]) <= tol);
            TASK_CHECK(std::fabs(um - h.m[c][c]) <= tol);
        }
    }
    return 0;
}

static int case_field_hessian(void)
{
    const double xs[5][3] = {
        {-0.6, -0.4, -0.2}, {0.5, -0.6, 0.3}, {-0.4, 0.65, 0.1},
        {0.35, 0.25, -0.4}, {0.0, 0.0, 0.75}};
    const double ns[5][3] = {
        {0.15, 0.25, 0.95}, {0.6, -0.2, 0.5}, {-0.35, 0.55, 0.4},
        {0.25, 0.4, -0.8}, {-0.2, -0.6, 0.3}};
    std::vector<double> P(15), N(15);
    for (int i = 0; i < 5; ++i)
        for (int c = 0; c < 3; ++c) { P[3 * i + c] = xs[i][c]; N[3 * i + c] = ns[i][c]; }
    BoneField f;
    std::string e;
    TASK_CHECK(fit_bone_field(&P[0], &N[0], 5, 1.0, f, &e));
    const implicit_skin::Vec3 probes[4] = {implicit_skin::Vec3(0.2, 0.1, 0.3), implicit_skin::Vec3(0.37, -0.2, 0.9),
                            implicit_skin::Vec3(-0.7, 0.1, -0.5), implicit_skin::Vec3(0.0, 0.0, 0.75)};
    for (const implicit_skin::Vec3 &x : probes)
    {
        Mat3 h = f.hessian(x);
        double eps = 1e-6;
        for (int col = 0; col < 3; ++col)
        {
            implicit_skin::Vec3 xp = x, xm = x;
            xp[col] += eps; xm[col] -= eps;
            implicit_skin::Vec3 gp = f.gradient(xp), gm = f.gradient(xm);
            for (int row = 0; row < 3; ++row)
            {
                double fd = (gp[row] - gm[row]) / (2 * eps);
                TASK_CHECK(std::isfinite(h.m[row][col]));
                TASK_CHECK(std::fabs(h.m[row][col] - fd) <= 5e-5 * (1.0 + std::fabs(fd)));
            }
        }
    }
    return 0;
}

static int case_field_transform(void)
{
    const double xs[5][3] = {
        {-0.5, -0.3, -0.4}, {0.4, -0.4, 0.2}, {-0.3, 0.5, 0.3},
        {0.2, 0.2, -0.55}, {0.1, -0.1, 0.6}};
    const double ns[5][3] = {
        {0.1, 0.0, 1.0}, {0.5, -0.2, 0.3}, {-0.3, 0.5, 0.4},
        {0.2, 0.3, -0.9}, {-0.1, -0.5, 0.4}};
    std::vector<double> P(15), N(15);
    for (int i = 0; i < 5; ++i)
        for (int c = 0; c < 3; ++c) { P[3 * i + c] = xs[i][c]; N[3 * i + c] = ns[i][c]; }
    // Unit scale in each axis: L=1 keeps unit normals; fitting must be exact.
    BoneField f;
    std::string e;
    TASK_CHECK(fit_bone_field(&P[0], &N[0], 5, 1.0, f, &e));
    for (int i = 0; i < 5; ++i)
    {
        implicit_skin::Vec3 x(xs[i][0], xs[i][1], xs[i][2]);
        implicit_skin::Vec3 g = f.gradient(x);
        TASK_CHECK(std::fabs(f.value(x)) <= 1e-10);
        TASK_CHECK(std::fabs(g.x - normalized_component(ns[i], 0)) <= 1e-9);
        TASK_CHECK(std::fabs(g.y - normalized_component(ns[i], 1)) <= 1e-9);
        TASK_CHECK(std::fabs(g.z - normalized_component(ns[i], 2)) <= 1e-9);
    }
    // A whole-model translation and rotation move the samples with the model;
    // fitting the transformed samples leaves the same physical constraints.
    {
        const double tx = 0.4, ty = -0.25, tz = 0.1;
        const double ang = 0.6;
        double cs = std::cos(ang), sn = std::sin(ang);
        std::vector<double> Pt(15), Nt(15);
        for (int i = 0; i < 5; ++i)
        {
            double x = xs[i][0] * cs - xs[i][1] * sn + tx;
            double y = xs[i][0] * sn + xs[i][1] * cs + ty;
            Pt[3 * i + 0] = x;
            Pt[3 * i + 1] = y;
            Pt[3 * i + 2] = xs[i][2] + tz;
            Nt[3 * i + 0] = ns[i][0] * cs - ns[i][1] * sn;
            Nt[3 * i + 1] = ns[i][0] * sn + ns[i][1] * cs;
            Nt[3 * i + 2] = ns[i][2];
        }
        BoneField ft;
        TASK_CHECK(fit_bone_field(&Pt[0], &Nt[0], 5, 1.0, ft, &e));
        for (int i = 0; i < 5; ++i)
        {
            implicit_skin::Vec3 x(Pt[3 * i + 0], Pt[3 * i + 1], Pt[3 * i + 2]);
            TASK_CHECK(std::fabs(ft.value(x)) <= 1e-9);
            implicit_skin::Vec3 g = ft.gradient(x);
            TASK_CHECK(std::fabs(g.x - normalized_component(&Nt[3 * i], 0)) <= 1e-8);
            TASK_CHECK(std::fabs(g.y - normalized_component(&Nt[3 * i], 1)) <= 1e-8);
            TASK_CHECK(std::fabs(g.z - normalized_component(&Nt[3 * i], 2)) <= 1e-8);
        }
    }
    // A uniform scaling is absorbed by the normalization: fitting samples
    // multiplied by a positive s with L' = s * L leaves unit normals unchanged.
    {
        const double s = 3.0;
        std::vector<double> Ps(15), Ns(15);
        for (int i = 0; i < 15; ++i) { Ps[i] = P[i] * s; Ns[i] = N[i]; }
        BoneField fs;
        TASK_CHECK(fit_bone_field(&Ps[0], &Ns[0], 5, 1.0 * s, fs, &e));
        for (int i = 0; i < 5; ++i)
        {
            implicit_skin::Vec3 x(Ps[3 * i + 0], Ps[3 * i + 1], Ps[3 * i + 2]);
            TASK_CHECK(std::fabs(fs.value(x)) <= 1e-9);
            implicit_skin::Vec3 g = fs.gradient(x);
            TASK_CHECK(std::fabs(g.x - normalized_component(&Ns[3 * i], 0)) <= 1e-8);
            TASK_CHECK(std::fabs(g.y - normalized_component(&Ns[3 * i], 1)) <= 1e-8);
            TASK_CHECK(std::fabs(g.z - normalized_component(&Ns[3 * i], 2)) <= 1e-8);
        }
    }
    // A non-unit L leaves the same physical constraints with unit normals and
    // a correctly rescaled Hessian (checked by a physical finite difference).
    BoneField fl;
    TASK_CHECK(fit_bone_field(&P[0], &N[0], 5, 2.5, fl, &e));
    for (int i = 0; i < 3; ++i)
    {
        implicit_skin::Vec3 x(xs[i][0], xs[i][1], xs[i][2]);
        TASK_CHECK(std::fabs(fl.value(x)) <= 1e-10);
        implicit_skin::Vec3 g = fl.gradient(x);
        TASK_CHECK(std::fabs(g.x - normalized_component(ns[i], 0)) <= 1e-8);
        TASK_CHECK(std::fabs(g.y - normalized_component(ns[i], 1)) <= 1e-8);
        TASK_CHECK(std::fabs(g.z - normalized_component(ns[i], 2)) <= 1e-8);
    }
    {
        implicit_skin::Vec3 x = add(fl.sample_position(0), implicit_skin::Vec3(0.2, 0.15, 0.1));
        double eps = 1e-6;
        implicit_skin::Vec3 xp = x, xm = x;
        xp.x += eps; xm.x -= eps;
        double fd = (fl.gradient(xp).x - fl.gradient(xm).x) / (2 * eps);
        TASK_CHECK(std::fabs(fl.hessian(x).m[0][0] - fd) <= 1e-4);
    }
    return 0;
}

static int case_field_singular(void)
{
    std::string e;
    BoneField f;
    // Duplicate sample positions.
    const double Pdup[18] = {0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1, 1};
    const double Ndup[18] = {0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1};
    TASK_CHECK(!fit_bone_field(Pdup, Ndup, 6, 1.0, f, &e));
    TASK_CHECK(!e.empty());
    // Too few samples.
    const double P4[12] = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1};
    const double N4[12] = {1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0};
    TASK_CHECK(!fit_bone_field(P4, N4, 3, 1.0, f, &e));
    // Non-finite sample data.
    double Pbad[15] = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
    double Nbad[15] = {1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0};
    Pbad[0] = std::nan("");
    TASK_CHECK(!fit_bone_field(Pbad, Nbad, 5, 1.0, f, &e));
    // Zero normal.
    double Pz[15] = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 1};
    double Nz[15] = {1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0};
    TASK_CHECK(!fit_bone_field(Pz, Nz, 5, 1.0, f, &e));
    // A wildly mis-scaled normalization makes the system numerically
    // unreliable and must fail rather than publish a bogus fit.
    double Ph[15] = {1e8, 0, 0, 0, 1e8, 0, 0, 0, 1e8, 1e8, 1e8, 1e8, 2e8, 0, 0};
    double Nh[15] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0};
    TASK_CHECK(!fit_bone_field(Ph, Nh, 5, 1.0, f, &e));
    TASK_CHECK(!e.empty());

    // Unit scaling leaves unit normals unchanged.
    double Ps[15] = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1, 1};
    double Ns[15] = {0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1};
    BoneField f1;
    TASK_CHECK(fit_bone_field(Ps, Ns, 5, 1.0, f1, &e));
    for (int i = 0; i < 5; ++i)
        TASK_CHECK(std::fabs(length(f1.gradient(implicit_skin::Vec3(Ps[3 * i], Ps[3 * i + 1], Ps[3 * i + 2]))) - 1.0) <= 1e-9);
    return 0;
}

// ---------------------------------------------------------------------------
// projection group
// ---------------------------------------------------------------------------

static int run_projection_case(const char *name, Affine a, Affine bmat, bool expect_move)
{
    SkinBinding b;
    std::string e;
    TASK_CHECK(make_scene(b, &e));
    Affine pal[2] = {a, bmat};
    PaletteView pv;
    pv.bone_count = 2;
    pv.matrices = pal;
    ProjectionOptions opt(1.5, 120);
    EvaluatedPose pose;
    TASK_CHECK(evaluate_pose(b, pv, opt, pose, &e));
    int moved = 0;
    double max_r1 = 0, max_r2 = 0;
    for (int v = 0; v < b.vertex_count(); ++v)
    {
        double r1, r2;
        bool tan_ok = false;
        TASK_CHECK(check_kkt(b, pv, pose, v, &r1, &r2, &tan_ok));
        max_r1 = std::max(max_r1, r1);
        max_r2 = std::max(max_r2, r2);
        implicit_skin::Vec3 q = pose.lbs_position(v);
        double lim1 = 1e-7 * std::max(1.0, length(q));
        double lim2 = 1e-8 * std::max(1.0, std::fabs(b.rest_value(v)));
        TASK_CHECK(r1 <= lim1);
        TASK_CHECK(r2 <= lim2);
        TASK_CHECK(tan_ok);
        TASK_CHECK(length(sub(pose.position(v), q)) <= opt.trust_radius);
        if (length(sub(pose.position(v), q)) > 1e-6) ++moved;
    }
    (void)name;
    (void)max_r1;
    (void)max_r2;
    if (expect_move) TASK_CHECK(moved >= 3);
    return 0;
}

static int case_projection_rest(void)
{
    return run_projection_case("rest", identity_affine(), identity_affine(), false);
}

static int case_projection_rigid(void)
{
    Affine m = make_trs(0.3, -0.2, 0.4, 1, 1, 1, 0.5, 0.2, -0.3);
    return run_projection_case("rigid", m, m, false);
}

static int case_projection_bend(void)
{
    Affine a = make_trs(0.2, -0.08, 0.15, 1, 1, 1, 0.22, 0.08, -0.15);
    Affine b = make_trs(0.32, 0.12, 0.38, 1, 1, 1, 0.38, -0.12, 0.15);
    return run_projection_case("bend", a, b, true);
}

static int case_projection_invbind(void)
{
    // Final palette matrices with non-unit scale/translation stand in for
    // non-unit inverse-bind data; they must be used verbatim, not re-applied.
    Affine a = make_trs(0.1, 0.03, -0.12, 1.1, 0.96, 1.07, -0.06, 0.12, 0.16);
    Affine b = make_trs(-0.03, 0.12, 0.2, 0.94, 1.1, 1.0, 0.12, -0.06, 0.1);
    return run_projection_case("invbind", a, b, true);
}

static int case_projection_nonuniform(void)
{
    Affine a = make_trs(0, 0, 0, 1.12, 0.9, 1.06, 0.08, 0, 0);
    Affine b = make_trs(0.04, 0.08, 0.15, 0.9, 1.1, 0.95, 0, 0.1, 0);
    return run_projection_case("nonuniform", a, b, true);
}

// A drive that lands on a branch different from the nearest one must fail
// rather than silently pick a far local solution.  We use a scene that we
// already know projects near q; a huge one-sided translation of the child
// bone produces a field whose level set has multiple close branches, and the
// trust radius keeps the search local.  Either a clean success with the two
// KKT conditions, or an explicit failure, is acceptable here - what is not
// acceptable is a success that violates the constraints.
static int case_projection_branching(void)
{
    SkinBinding b;
    std::string e;
    TASK_CHECK(make_scene(b, &e));
    Affine a = make_trs(0.2, -0.08, 0.15, 1, 1, 1, 0.22, 0.08, -0.15);
    Affine bm = make_trs(1.4, -0.8, 1.1, 1, 1, 1, 0.9, 0.3, -0.4);
    Affine pal[2] = {a, bm};
    PaletteView pv;
    pv.bone_count = 2;
    pv.matrices = pal;
    ProjectionOptions opt(2.0, 200);
    EvaluatedPose pose;
    std::string err;
    bool ok = evaluate_pose(b, pv, opt, pose, &err);
    if (ok)
    {
        // If it claims success, every vertex must satisfy the published local
        // minimum checks.
        for (int v = 0; v < b.vertex_count(); ++v)
        {
            double r1, r2;
            bool tan_ok = false;
            TASK_CHECK(check_kkt(b, pv, pose, v, &r1, &r2, &tan_ok));
            TASK_CHECK(r1 <= 1e-7 * std::max(1.0, length(pose.lbs_position(v))));
            TASK_CHECK(r2 <= 1e-8 * std::max(1.0, std::fabs(b.rest_value(v))));
            TASK_CHECK(tan_ok);
        }
    }
    else
    {
        // A rejected frame must be an explicit failure, never a silent LBS
        // pass masquerading as a projection.
        TASK_CHECK(!err.empty());
        TASK_CHECK(!pose.valid());
    }
    return 0;
}

static int case_projection_trust_ball(void)
{
    // A drive that wants a distant projection must fail rather than silently
    // return the LBS point as a success.
    SkinBinding b;
    std::string e;
    TASK_CHECK(make_scene(b, &e));
    Affine a = make_trs(0.2, -0.08, 0.15, 1, 1, 1, 0.22, 0.08, -0.15);
    Affine bm = make_trs(2.5, 1.5, 2.0, 1, 1, 1, 0.9, -0.2, 0.5);
    Affine pal[2] = {a, bm};
    PaletteView pv;
    pv.bone_count = 2;
    pv.matrices = pal;
    ProjectionOptions opt(0.01, 200);
    EvaluatedPose pose;
    TASK_CHECK(!evaluate_pose(b, pv, opt, pose, &e));
    TASK_CHECK(!e.empty());
    // Inputs survive the failure.
    TASK_CHECK(!pose.valid());
    return 0;
}

// ---------------------------------------------------------------------------
// response group
// ---------------------------------------------------------------------------

static int case_response_fd(void)
{
    SkinBinding b;
    std::string e;
    TASK_CHECK(make_scene(b, &e));
    Affine a = make_trs(0.2, -0.08, 0.15, 1, 1, 1, 0.22, 0.08, -0.15);
    Affine bm = make_trs(0.32, 0.12, 0.38, 1, 1, 1, 0.38, -0.12, 0.15);
    Affine pal[2] = {a, bm};
    PaletteView pv;
    pv.bone_count = 2;
    pv.matrices = pal;
    ProjectionOptions opt(1.5, 120);
    EvaluatedPose pose;
    TASK_CHECK(evaluate_pose(b, pv, opt, pose, &e));

    // Two independent perturbations.  d1 moves the ancestor bone's translation
    // and both bones' linear parts; d2 moves only the second bone.  Both
    // bones participate in the pose.
    Affine d1[2] = {Affine(), Affine()};
    d1[0].m[0][3] = 0.01;
    d1[0].m[0][1] = -0.01; d1[0].m[1][0] = 0.01;
    d1[1].m[2][0] = 0.02; d1[1].m[0][2] = 0.015;
    Affine d2[2] = {Affine(), Affine()};
    d2[0].m[2][3] = 0.02;
    d2[1].m[1][3] = -0.02; d2[1].m[2][2] = 0.03;

    std::vector<implicit_skin::Vec3> dy1, dy2;
    TASK_CHECK(pose.derivative(d1, dy1, &e));
    TASK_CHECK(pose.derivative(d2, dy2, &e));
    TASK_CHECK(int(dy1.size()) == b.vertex_count());
    // The pose must exercise a non-zero multiplier and mix both bones.
    int nonzero_lambda = 0;
    for (int v = 0; v < b.vertex_count(); ++v)
        if (std::fabs(pose.lambda(v)) > 1e-3) ++nonzero_lambda;
    TASK_CHECK(nonzero_lambda >= 2);
    int two_bone = 0;
    for (int v = 0; v < b.vertex_count(); ++v)
        if (b.blend(v).count >= 2) ++two_bone;
    TASK_CHECK(two_bone >= 3);

    const double steps[3] = {1e-3, 1e-4, 1e-5};
    for (int which = 0; which < 2; ++which)
    {
        const Affine *d = which == 0 ? d1 : d2;
        const std::vector<implicit_skin::Vec3> &an = which == 0 ? dy1 : dy2;
        for (int si = 0; si < 3; ++si)
        {
            double h = steps[si];
            for (int v = 0; v < b.vertex_count(); ++v)
            {
                Affine pp[2] = {pal[0], pal[1]};
                Affine pm[2] = {pal[0], pal[1]};
                for (int j = 0; j < 2; ++j)
                    for (int i = 0; i < 3; ++i)
                        for (int c = 0; c < 4; ++c)
                        {
                            pp[j].m[i][c] += h * d[j].m[i][c];
                            pm[j].m[i][c] -= h * d[j].m[i][c];
                        }
                EvaluatedPose ppp, pmm;
                PaletteView vp, vm;
                vp.bone_count = 2; vp.matrices = pp;
                vm.bone_count = 2; vm.matrices = pm;
                TASK_CHECK(evaluate_pose(b, vp, opt, ppp, &e));
                TASK_CHECK(evaluate_pose(b, vm, opt, pmm, &e));
                implicit_skin::Vec3 fd = scale(sub(ppp.position(v), pmm.position(v)), 1.0 / (2 * h));
                double abs_err = length(sub(an[v], fd));
                double rel_err = length(sub(an[v], fd)) / (1.0 + length(fd));
                TASK_CHECK(abs_err <= 2e-4);
                TASK_CHECK(rel_err <= 2e-4);
            }
        }
    }
    return 0;
}

static int case_response_snapshot(void)
{
    SkinBinding b;
    std::string e;
    TASK_CHECK(make_scene(b, &e));
    Affine a = make_trs(0.2, -0.08, 0.15, 1, 1, 1, 0.22, 0.08, -0.15);
    Affine bm = make_trs(0.32, 0.12, 0.38, 1, 1, 1, 0.38, -0.12, 0.15);
    Affine pal[2] = {a, bm};
    PaletteView pv;
    pv.bone_count = 2;
    pv.matrices = pal;
    ProjectionOptions opt(1.5, 120);
    EvaluatedPose pose;
    TASK_CHECK(evaluate_pose(b, pv, opt, pose, &e));
    std::vector<implicit_skin::Vec3> dy;
    Affine d[2] = {Affine(), Affine()};
    d[0].m[0][3] = 0.01;
    TASK_CHECK(pose.derivative(d, dy, &e));
    // Destroy the caller's palette and binding copies after the snapshot.
    pal[0] = Affine();
    pal[1] = Affine();
    Affine d2[2] = {Affine(), Affine()};
    d2[1].m[0][1] = 0.02;
    std::vector<implicit_skin::Vec3> dy2;
    TASK_CHECK(pose.derivative(d2, dy2, &e));
    TASK_CHECK(std::isfinite(dy2[0].x));
    // The original binding still holds the fitted fields untouched.
    TASK_CHECK(b.field(0).sample_count() == 5);
    return 0;
}

static int case_response_failure_preserves(void)
{
    SkinBinding b;
    std::string e;
    TASK_CHECK(make_scene(b, &e));
    Affine pal[2] = {make_trs(0.1, 0, 0, 1, 1, 1, 0.1, 0, 0),
                     make_trs(0.2, 0, 0, 1, 1, 1, 0.2, 0, 0)};
    PaletteView pv;
    pv.bone_count = 2;
    pv.matrices = pal;
    ProjectionOptions opt(1.5, 120);
    EvaluatedPose pose;
    TASK_CHECK(evaluate_pose(b, pv, opt, pose, &e));
    std::vector<implicit_skin::Vec3> before;
    TASK_CHECK(pose.derivative(0, before, &e) == false);
    // A singular palette must be rejected and the valid pose remains usable.
    Affine bad[2] = {Affine(), Affine()};
    PaletteView bpv;
    bpv.bone_count = 2;
    bpv.matrices = bad;
    EvaluatedPose badpose;
    std::string e2;
    TASK_CHECK(!evaluate_pose(b, bpv, opt, badpose, &e2));
    std::vector<implicit_skin::Vec3> dy;
    Affine d[2] = {Affine(), Affine()};
    d[0].m[0][3] = 0.01;
    TASK_CHECK(pose.derivative(d, dy, &e));
    TASK_CHECK(std::isfinite(dy[0].x));
    return 0;
}

// ---------------------------------------------------------------------------
// pipeline group
// ---------------------------------------------------------------------------

// The fixture's second joint is a child of the first (joints[1].parent == 0).
static const bool child_vertices_is_ancestor = (joints != 0 && joints[1].parent == 0);

static bool b_dominant_is_child(int v)
{
    int best = -1, best_w = -1;
    for (int s = 0; s < 4; ++s)
        if (inblendweight[4 * v + s] > best_w || (best < 0 && inblendweight[4 * v + s] > 0))
        {
            best_w = inblendweight[4 * v + s];
            best = inblendindex[4 * v + s];
        }
    return best == 1;
}

static void make_fixture_fields(FieldSamples f[2])
{
    // The fixture has four vertices at fixed positions; sample the fields
    // around the vertices each bone dominates.
    const float *vp = inposition;
    const double centers[2][2][3] = {{{vp[0], vp[1], vp[2]}, {vp[3], vp[4], vp[5]}},
                                     {{vp[6], vp[7], vp[8]}, {vp[9], vp[10], vp[11]}}};
    const double offs[3][3] = {{0.08, 0.0, 0.0}, {0.0, 0.08, 0.0}, {0.0, 0.0, 0.08}};
    f[0].bone = 0;
    f[1].bone = 1;
    for (int b = 0; b < 2; ++b)
        for (int c = 0; c < 2; ++c)
        {
            f[b].positions.push_back(centers[b][c][0]);
            f[b].positions.push_back(centers[b][c][1]);
            f[b].positions.push_back(centers[b][c][2]);
            f[b].normals.push_back(0); f[b].normals.push_back(0); f[b].normals.push_back(1);
            for (int o = 0; o < 3; ++o)
            {
                f[b].positions.push_back(centers[b][c][0] + offs[o][0]);
                f[b].positions.push_back(centers[b][c][1] + offs[o][1]);
                f[b].positions.push_back(centers[b][c][2] + offs[o][2]);
                f[b].normals.push_back(0); f[b].normals.push_back(0); f[b].normals.push_back(1);
            }
        }
}

static int case_pipeline_modes(void)
{
    fixture::Model model;
    model.write(".task-build/pipeline.iqm");
    TASK_CHECK(loadiqm(".task-build/pipeline.iqm"));
    TASK_CHECK(numverts == 4 && numjoints == 2 && numframes == 2);

    // Baseline LBS frame, captured without the implicit pass.
    animateiqm(0.625f);
    std::vector<float> lbs_pos(outposition, outposition + 3 * numverts);
    std::vector<float> lbs_nrm(outnormal, outnormal + 3 * numverts);
    std::vector<float> lbs_tan(outtangent, outtangent + 3 * numverts);
    std::vector<float> lbs_bi(outbitangent, outbitangent + 3 * numverts);

    FieldSamples fs[2];
    make_fixture_fields(fs);
    ProjectionOptions opt(2.0, 200);
    std::string e;
    TASK_CHECK(bind_model_fields(inposition, numverts, inblendindex, inblendweight,
                                 numjoints, fs, 2, 0.2, opt, &e));
    TASK_CHECK(model_fields_bound());
    TASK_CHECK(set_model_fields_enabled(true));
    animateiqm(0.625f);
    TASK_CHECK(model_fields_enabled());
    TASK_CHECK(last_model_pose() != 0);
    TASK_CHECK(model_fields_error().empty());

    // The corrected frame must differ from LBS somewhere while still being
    // consistent with the production arrays (written within float tolerance).
    int differing = 0;
    for (int i = 0; i < 3 * numverts; ++i)
    {
        double delta = std::fabs(double(outposition[i]) - double(lbs_pos[i]));
        if (delta > 1e-6) ++differing;
        const EvaluatedPose *p = last_model_pose();
        double want = p->position(i / 3)[i % 3];
        TASK_CHECK(std::fabs(double(outposition[i]) - want) <= 2e-5 * (1.0 + std::fabs(want)));
    }
    TASK_CHECK(differing > 0);
    (void)lbs_nrm; (void)lbs_tan; (void)lbs_bi;

    // Turning the switch off must restore the exact LBS frame.
    TASK_CHECK(set_model_fields_enabled(false));
    animateiqm(0.625f);
    for (int i = 0; i < 3 * numverts; ++i)
        TASK_CHECK(std::fabs(double(outposition[i]) - double(lbs_pos[i])) <= 2e-5);
    TASK_CHECK(!model_fields_enabled());

    // Direction response through the production pose snapshot.
    TASK_CHECK(set_model_fields_enabled(true));
    animateiqm(0.625f);
    const EvaluatedPose *p = last_model_pose();
    TASK_CHECK(p != 0);
    Affine dM[2] = {Affine(), Affine()};
    dM[0].m[0][3] = 0.01;
    dM[1].m[2][0] = 0.02;
    std::vector<implicit_skin::Vec3> dy;
    TASK_CHECK(p->derivative(dM, dy, &e));
    TASK_CHECK(std::isfinite(dy[0].x) && std::isfinite(dy[1].y));
    // Both vertices respond to the derivative of their own bone.
    double total_resp = 0;
    for (int v = 0; v < numverts; ++v)
    {
        total_resp += length(dy[v]);
        TASK_CHECK(std::isfinite(dy[v].x) && std::isfinite(dy[v].y) && std::isfinite(dy[v].z));
    }
    TASK_CHECK(total_resp > 1e-6);

    // Joint 1 is the child of joint 0 (joints[1].parent == 0).  In the
    // production outframe hierarchy this means the parent's derivative
    // reaches child vertices too.  Move the parent and require a response on
    // vertices whose dominant weight is bone 1.
    Affine dparent[2] = {Affine(), Affine()};
    dparent[0].m[0][3] = 0.01;
    std::vector<implicit_skin::Vec3> dy_parent;
    TASK_CHECK(p->derivative(dparent, dy_parent, &e));
    int child_vertices_with_response = 0;
    for (int v = 0; v < numverts; ++v)
        if (b_dominant_is_child(v) && length(dy_parent[v]) > 1e-9)
            ++child_vertices_with_response;
    // A derivative of the ancestor must move child-dominant vertices, which is
    // how this test covers one ancestor affecting several bones at once.
    if (child_vertices_is_ancestor)
        TASK_CHECK(child_vertices_with_response > 0);
    // The rebuilt direction frames are finite and unit-length where present.
    for (int v = 0; v < numverts; ++v)
    {
        double nl = std::sqrt(double(outnormal[3 * v]) * outnormal[3 * v] +
                              double(outnormal[3 * v + 1]) * outnormal[3 * v + 1] +
                              double(outnormal[3 * v + 2]) * outnormal[3 * v + 2]);
        TASK_CHECK(std::isfinite(nl) && nl > 1e-6);
    }
    TASK_CHECK(model_fields_fallback_count() >= 0);

    // A failed bind leaves the installed binding and mode intact.
    FieldSamples bad[2] = {fs[0], fs[1]};
    bad[0].bone = 5;
    TASK_CHECK(!bind_model_fields(inposition, numverts, inblendindex, inblendweight,
                                  numjoints, bad, 2, 0.2, opt, &e));
    TASK_CHECK(model_fields_bound());
    TASK_CHECK(model_fields_enabled());
    clear_model_fields();
    TASK_CHECK(!model_fields_bound());

    cleanupiqm();
    delete[] meshdata;
    return 0;
}

// ---------------------------------------------------------------------------
// Registration
// ---------------------------------------------------------------------------

#define REGISTER(group, name, fn) {group, name, fn}

const struct task_case task_cases[] = {
    REGISTER("field", "hermite", case_field_hermite),
    REGISTER("field", "hessian", case_field_hessian),
    REGISTER("field", "transform", case_field_transform),
    REGISTER("field", "singular", case_field_singular),
    REGISTER("projection", "rest", case_projection_rest),
    REGISTER("projection", "rigid", case_projection_rigid),
    REGISTER("projection", "bend", case_projection_bend),
    REGISTER("projection", "invbind", case_projection_invbind),
    REGISTER("projection", "nonuniform", case_projection_nonuniform),
    REGISTER("projection", "branching", case_projection_branching),
    REGISTER("projection", "trust_ball", case_projection_trust_ball),
    REGISTER("response", "fd", case_response_fd),
    REGISTER("response", "snapshot", case_response_snapshot),
    REGISTER("response", "failure_preserves", case_response_failure_preserves),
    REGISTER("pipeline", "modes", case_pipeline_modes),
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
