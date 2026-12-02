#include "demo/implicit_skin.h"

#include "demo/util.h"
#include "demo/geom.h"
#include "demo/iqm.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <sstream>

namespace implicit_skin {
namespace {

// ---------------------------------------------------------------------------
// Dense helpers
// ---------------------------------------------------------------------------

inline bool all_finite(const double *v, int n)
{
    for (int i = 0; i < n; ++i)
        if (!std::isfinite(v[i])) return false;
    return true;
}

inline double maxd(double a, double b) { return a > b ? a : b; }

// Partial-pivoting Gaussian elimination.  Returns false when numerically
// singular.  A and b are consumed by value.
bool solve_dense(std::vector<double> A, std::vector<double> b, int n,
                 std::vector<double> &x)
{
    x.assign(size_t(n), 0.0);
    if (n <= 0) return false;
    double max_abs = 0;
    for (size_t i = 0; i < A.size(); ++i)
    {
        if (!std::isfinite(A[i])) return false;
        max_abs = maxd(max_abs, std::fabs(A[i]));
    }
    if (!(max_abs > 0)) return false;
    // A pivot far below the largest original entry signals a numerically
    // unreliable system rather than a solvable one.
    for (int c = 0; c < n; ++c)
    {
        int pivot = c;
        double best = std::fabs(A[size_t(c) * n + c]);
        for (int r = c + 1; r < n; ++r)
        {
            double v = std::fabs(A[size_t(r) * n + c]);
            if (v > best) { best = v; pivot = r; }
        }
        if (!(best > 1e-13 * max_abs)) return false;
        if (pivot != c)
        {
            for (int k = 0; k < n; ++k)
                std::swap(A[size_t(c) * n + k], A[size_t(pivot) * n + k]);
            std::swap(b[size_t(c)], b[size_t(pivot)]);
        }
        double pv = A[size_t(c) * n + c];
        for (int r = c + 1; r < n; ++r)
        {
            double f = A[size_t(r) * n + c] / pv;
            if (f == 0) continue;
            for (int k = c; k < n; ++k)
                A[size_t(r) * n + k] -= f * A[size_t(c) * n + k];
            b[size_t(r)] -= f * b[size_t(c)];
        }
    }
    for (int r = n - 1; r >= 0; --r)
    {
        double s = b[size_t(r)];
        for (int k = r + 1; k < n; ++k) s -= A[size_t(r) * n + k] * x[size_t(k)];
        double d = A[size_t(r) * n + r];
        if (!(std::fabs(d) > 1e-13 * max_abs)) return false;
        x[size_t(r)] = s / d;
    }
    for (int i = 0; i < n; ++i)
        if (!std::isfinite(x[size_t(i)]) || std::fabs(x[size_t(i)]) > 1e300) return false;
    return true;
}

bool inverse3(const double in[3][3], double out[3][3])
{
    double c00 = in[1][1] * in[2][2] - in[1][2] * in[2][1];
    double c01 = in[1][2] * in[2][0] - in[1][0] * in[2][2];
    double c02 = in[1][0] * in[2][1] - in[1][1] * in[2][0];
    double det = in[0][0] * c00 + in[0][1] * c01 + in[0][2] * c02;
    double s = std::fabs(in[0][0]) + std::fabs(in[1][1]) + std::fabs(in[2][2]);
    if (!std::isfinite(det) || !(s > 0) || std::fabs(det) <= 1e-14 * s * s * s) return false;
    double inv = 1.0 / det;
    out[0][0] = c00 * inv;
    out[0][1] = (in[0][2] * in[2][1] - in[0][1] * in[2][2]) * inv;
    out[0][2] = (in[0][1] * in[1][2] - in[0][2] * in[1][1]) * inv;
    out[1][0] = c01 * inv;
    out[1][1] = (in[0][0] * in[2][2] - in[0][2] * in[2][0]) * inv;
    out[1][2] = (in[0][2] * in[1][0] - in[0][0] * in[1][2]) * inv;
    out[2][0] = c02 * inv;
    out[2][1] = (in[0][1] * in[2][0] - in[0][0] * in[2][1]) * inv;
    out[2][2] = (in[0][0] * in[1][1] - in[0][1] * in[1][0]) * inv;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            if (!std::isfinite(out[i][j])) return false;
    return true;
}

// r^5 kernel with continuous zero derivatives through third order at r=0.
struct Kernel
{
    double phi = 0;
    Vec3 g;
    Mat3 H;
};

Kernel kernel_eval(const Vec3 &d)
{
    Kernel k;
    double r2 = d.x * d.x + d.y * d.y + d.z * d.z;
    double r = std::sqrt(r2);
    if (!(r > 0)) return k; // Mat3 and Vec3 default-initialize to zero
    double r3 = r2 * r;
    k.phi = r3 * r2;
    k.g = Vec3(5.0 * r3 * d.x, 5.0 * r3 * d.y, 5.0 * r3 * d.z);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            k.H.m[i][j] = 15.0 * r * d[i] * d[j] + (i == j ? 5.0 * r3 : 0.0);
    return k;
}

// T[i][j] = sum_m beta_m d_m d_i d_j / |d|; the factor multiplying 15 in the
// beta term's third derivative, and hence in the field Hessian.
Mat3 third_beta(const Vec3 &d, const Vec3 &beta)
{
    Mat3 T;
    double r2 = d.x * d.x + d.y * d.y + d.z * d.z;
    double r = std::sqrt(r2);
    if (!(r > 0)) return T;
    double bd = dot(beta, d);
    double bv[3] = {beta.x, beta.y, beta.z};
    double dv[3] = {d.x, d.y, d.z};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            T.m[i][j] = 15.0 * ((bd * dv[i] * dv[j]) / r +
                                r * (bv[i] * dv[j] + dv[i] * bv[j] +
                                     (i == j ? bd : 0.0)));
    return T;
}

struct NormField
{
    double value = 0;
    Vec3 grad;
    Mat3 hess;
};

NormField norm_eval(const std::vector<Vec3> &npos, const std::vector<double> &coef,
                    const Vec3 &u)
{
    NormField out;
    int m = int(npos.size());
    for (int i = 0; i < m; ++i)
    {
        Vec3 d = sub(u, npos[size_t(i)]);
        Kernel k = kernel_eval(d);
        double a = coef[size_t(4 * i + 0)];
        Vec3 b(coef[size_t(4 * i + 1)], coef[size_t(4 * i + 2)],
               coef[size_t(4 * i + 3)]);
        Vec3 hb;
        for (int q = 0; q < 3; ++q)
            hb[q] = k.H.m[q][0] * b.x + k.H.m[q][1] * b.y + k.H.m[q][2] * b.z;
        out.value += a * k.phi + dot(b, k.g);
        out.grad.x += a * k.g.x + hb.x;
        out.grad.y += a * k.g.y + hb.y;
        out.grad.z += a * k.g.z + hb.z;
        Mat3 T = third_beta(d, b);
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                out.hess.m[r][c] += a * k.H.m[r][c] + T.m[r][c];
    }
    return out;
}

Mat3 affine_hess(const Affine &a, const Mat3 &h)
{
    Mat3 r;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
        {
            double s = 0;
            for (int k = 0; k < 3; ++k)
                for (int l = 0; l < 3; ++l)
                    s += a.m[k][i] * h.m[k][l] * a.m[l][j];
            r.m[i][j] = s;
        }
    return r;
}

} // namespace

// ---------------------------------------------------------------------------
// Public geometry
// ---------------------------------------------------------------------------

Mat3::Mat3()
{
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) m[i][j] = 0;
}

Affine::Affine()
{
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j) m[i][j] = 0;
}

Affine identity_affine()
{
    Affine a;
    for (int i = 0; i < 3; ++i) a.m[i][i] = 1;
    return a;
}

Affine affine_from_matrix3x4(const Matrix3x4 &m)
{
    Affine a;
    const Vec4 rows[3] = {m.a, m.b, m.c};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j) a.m[i][j] = rows[i][j];
    return a;
}

Vec3 affine_point(const Affine &a, const Vec3 &p)
{
    return Vec3(a.m[0][0] * p.x + a.m[0][1] * p.y + a.m[0][2] * p.z + a.m[0][3],
                a.m[1][0] * p.x + a.m[1][1] * p.y + a.m[1][2] * p.z + a.m[1][3],
                a.m[2][0] * p.x + a.m[2][1] * p.y + a.m[2][2] * p.z + a.m[2][3]);
}

Vec3 affine_linear(const Affine &a, const Vec3 &p)
{
    return Vec3(a.m[0][0] * p.x + a.m[0][1] * p.y + a.m[0][2] * p.z,
                a.m[1][0] * p.x + a.m[1][1] * p.y + a.m[1][2] * p.z,
                a.m[2][0] * p.x + a.m[2][1] * p.y + a.m[2][2] * p.z);
}

Vec3 affine_linear_transpose(const Affine &a, const Vec3 &p)
{
    return Vec3(a.m[0][0] * p.x + a.m[1][0] * p.y + a.m[2][0] * p.z,
                a.m[0][1] * p.x + a.m[1][1] * p.y + a.m[2][1] * p.z,
                a.m[0][2] * p.x + a.m[1][2] * p.y + a.m[2][2] * p.z);
}

bool affine_valid(const Affine &a)
{
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j)
            if (!std::isfinite(a.m[i][j])) return false;
    return true;
}

bool affine_inverse(const Affine &a, Affine &out)
{
    double lin[3][3];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) lin[i][j] = a.m[i][j];
    double r[3][3];
    if (!inverse3(lin, r)) return false;
    Affine res;
    for (int i = 0; i < 3; ++i)
    {
        for (int j = 0; j < 3; ++j) res.m[i][j] = r[i][j];
        res.m[i][3] = -(r[i][0] * a.m[0][3] + r[i][1] * a.m[1][3] + r[i][2] * a.m[2][3]);
    }
    if (!affine_valid(res)) return false;
    out = res;
    return true;
}

bool projection_options_valid(const ProjectionOptions &o)
{
    return std::isfinite(o.trust_radius) && o.trust_radius > 0 &&
           o.max_iterations >= 1 && o.max_iterations <= 100000;
}

// ---------------------------------------------------------------------------
// BoneField
// ---------------------------------------------------------------------------

BoneField::BoneField() : valid_(false), scale_(0) {}

void BoneField::evaluate(const Vec3 &x, double &value, Vec3 &gradient, Mat3 &hessian) const
{
    if (!valid_)
    {
        value = 0;
        gradient = Vec3();
        hessian = Mat3();
        return;
    }
    double inv = 1.0 / scale_;
    Vec3 u(x.x * inv, x.y * inv, x.z * inv);
    NormField nf = norm_eval(norm_pos_, coefficients_, u);
    value = scale_ * nf.value;
    gradient = nf.grad;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) hessian.m[i][j] = nf.hess.m[i][j] * inv;
}

double BoneField::value(const Vec3 &x) const
{
    double value = 0; Vec3 g; Mat3 h;
    evaluate(x, value, g, h);
    return value;
}

Vec3 BoneField::gradient(const Vec3 &x) const
{
    double value = 0; Vec3 g; Mat3 h;
    evaluate(x, value, g, h);
    return g;
}

Mat3 BoneField::hessian(const Vec3 &x) const
{
    double value = 0; Vec3 g; Mat3 h;
    evaluate(x, value, g, h);
    return h;
}

bool fit_bone_field(const double *positions, const double *normals,
                    int sample_count, double coordinate_scale,
                    BoneField &out, std::string *error)
{
    if (error) error->clear();
    if (sample_count < 4 || sample_count > 64)
    {
        if (error) *error = "field sample count must be in [4,64]";
        return false;
    }
    if (!(coordinate_scale > 0) || !std::isfinite(coordinate_scale))
    {
        if (error) *error = "coordinate scale must be finite and positive";
        return false;
    }
    if (!positions || !normals)
    {
        if (error) *error = "null field sample array";
        return false;
    }
    if (!all_finite(positions, 3 * sample_count) || !all_finite(normals, 3 * sample_count))
    {
        if (error) *error = "field samples contain non-finite values";
        return false;
    }

    int m = sample_count;
    std::vector<Vec3> pos(static_cast<size_t>(m));
    std::vector<Vec3> nor(static_cast<size_t>(m));
    std::vector<Vec3> npos(static_cast<size_t>(m));
    for (int i = 0; i < m; ++i)
    {
        pos[size_t(i)] = Vec3(positions[3 * i], positions[3 * i + 1], positions[3 * i + 2]);
        double nx = normals[3 * i], ny = normals[3 * i + 1], nz = normals[3 * i + 2];
        double len = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (!(len > 0) || !std::isfinite(len))
        {
            if (error) *error = "field sample normal is zero or non-finite";
            return false;
        }
        nor[size_t(i)] = Vec3(nx / len, ny / len, nz / len);
        npos[size_t(i)] = Vec3(pos[size_t(i)].x / coordinate_scale,
                               pos[size_t(i)].y / coordinate_scale,
                               pos[size_t(i)].z / coordinate_scale);
    }
    for (int i = 0; i < m; ++i)
        for (int j = i + 1; j < m; ++j)
            if (pos[size_t(i)].x == pos[size_t(j)].x &&
                pos[size_t(i)].y == pos[size_t(j)].y &&
                pos[size_t(i)].z == pos[size_t(j)].z)
            {
                if (error) *error = "duplicate field sample positions";
                return false;
            }

    int n = 4 * m;
    std::vector<double> A(size_t(n) * size_t(n), 0.0);
    std::vector<double> rhs(size_t(n), 0.0);
    for (int k = 0; k < m; ++k)
    {
        int r0 = 4 * k;
        for (int i = 0; i < m; ++i)
        {
            int c0 = 4 * i;
            Vec3 d = sub(npos[size_t(k)], npos[size_t(i)]);
            Kernel ker = kernel_eval(d);
            double gv[3] = {ker.g.x, ker.g.y, ker.g.z};
            A[size_t(r0 + 0) * n + size_t(c0 + 0)] += ker.phi;
            for (int s = 0; s < 3; ++s)
                A[size_t(r0 + 0) * n + size_t(c0 + 1 + s)] += gv[s];
            for (int q = 0; q < 3; ++q)
            {
                A[size_t(r0 + 1 + q) * n + size_t(c0 + 0)] += gv[q];
                for (int s = 0; s < 3; ++s)
                    A[size_t(r0 + 1 + q) * n + size_t(c0 + 1 + s)] += ker.H.m[q][s];
            }
        }
        rhs[size_t(r0 + 0)] = 0.0;
        rhs[size_t(r0 + 1)] = nor[size_t(k)].x;
        rhs[size_t(r0 + 2)] = nor[size_t(k)].y;
        rhs[size_t(r0 + 3)] = nor[size_t(k)].z;
    }

    std::vector<double> coef;
    if (!solve_dense(A, rhs, n, coef))
    {
        if (error) *error = "Hermite system is singular or numerically unreliable";
        return false;
    }

    for (int k = 0; k < m; ++k)
    {
        NormField nf = norm_eval(npos, coef, npos[size_t(k)]);
        Vec3 dg = sub(nf.grad, nor[size_t(k)]);
        if (!std::isfinite(nf.value) || !std::isfinite(dg.x) ||
            !std::isfinite(dg.y) || !std::isfinite(dg.z))
        {
            if (error) *error = "fitted field contains non-finite values";
            return false;
        }
        if (std::fabs(nf.value) > 1e-6 ||
            std::fabs(dg.x) > 1e-6 || std::fabs(dg.y) > 1e-6 || std::fabs(dg.z) > 1e-6)
        {
            if (error) *error = "fitted field violates the Hermite constraints";
            return false;
        }
    }

    BoneField field;
    field.valid_ = true;
    field.scale_ = coordinate_scale;
    field.positions_ = pos;
    field.normals_ = nor;
    field.norm_pos_ = npos;
    field.coefficients_ = coef;
    out = field;
    return true;
}

// ---------------------------------------------------------------------------
// Posed field
// ---------------------------------------------------------------------------

struct FieldStateData
{
    Vec3 z;
    Vec3 gz;
    Mat3 hz;
    double weight;
    FieldStateData() : weight(0) {}
};

bool posed_eval_full(const SkinBinding &binding, const std::vector<Affine> &inverse,
                     const Vec3 &x, double tau, FieldValue &out,
                     std::vector<FieldStateData> *states, std::string *error)
{
    int m = binding.field_count();
    if (m <= 0) { if (error) *error = "binding has no fields"; return false; }
    if (states) states->assign(static_cast<size_t>(m), FieldStateData());
    std::vector<double> fval(static_cast<size_t>(m));
    std::vector<Vec3> gz(static_cast<size_t>(m));
    std::vector<Vec3> gY(static_cast<size_t>(m));
    std::vector<Mat3> hz(static_cast<size_t>(m));
    std::vector<Mat3> hY(static_cast<size_t>(m));
    std::vector<Vec3> zval(static_cast<size_t>(m));
    std::vector<double> soft(static_cast<size_t>(m));
    double fmin = std::numeric_limits<double>::infinity();
    for (int j = 0; j < m; ++j)
    {
        int bone = binding.field_bone(j);
        const Affine &B = inverse[size_t(bone)];
        Vec3 z = affine_point(B, x);
        const BoneField &field = binding.field(j);
        double f;
        Vec3 g;
        Mat3 h;
        field.evaluate(z, f, g, h);
        zval[size_t(j)] = z;
        gz[size_t(j)] = g;
        hz[size_t(j)] = h;
        gY[size_t(j)] = affine_linear_transpose(B, g);
        hY[size_t(j)] = affine_hess(B, h);
        fval[size_t(j)] = f;
        if (!std::isfinite(f) || !std::isfinite(g.x) || !std::isfinite(g.y) ||
            !std::isfinite(g.z) || !std::isfinite(gY[size_t(j)].x) ||
            !std::isfinite(gY[size_t(j)].y) || !std::isfinite(gY[size_t(j)].z) ||
            !std::isfinite(hY[size_t(j)].m[0][0]))
        {
            if (error) *error = "non-finite bone field query";
            return false;
        }
        fmin = std::min(fmin, f);
    }
    if (!std::isfinite(fmin)) { if (error) *error = "non-finite posed field"; return false; }
    double sum = 0;
    for (int j = 0; j < m; ++j)
    {
        soft[size_t(j)] = std::exp(-(fval[size_t(j)] - fmin) / tau);
        sum += soft[size_t(j)];
    }
    if (!(sum > 0) || !std::isfinite(sum))
    {
        if (error) *error = "softmin normalization underflowed";
        return false;
    }
    Vec3 gF;
    for (int j = 0; j < m; ++j)
    {
        double w = soft[size_t(j)] / sum;
        gF.x += w * gY[size_t(j)].x;
        gF.y += w * gY[size_t(j)].y;
        gF.z += w * gY[size_t(j)].z;
    }
    Mat3 hF;
    for (int j = 0; j < m; ++j)
    {
        double w = soft[size_t(j)] / sum;
        for (int a = 0; a < 3; ++a)
            for (int b = 0; b < 3; ++b)
                hF.m[a][b] += w * (hY[size_t(j)].m[a][b] -
                                   gY[size_t(j)][a] * gY[size_t(j)][b] / tau);
        if (states)
        {
            FieldStateData &st = (*states)[static_cast<size_t>(j)];
            st.z = zval[size_t(j)];
            st.gz = gz[size_t(j)];
            st.hz = hz[size_t(j)];
            st.weight = w;
        }
    }
    for (int a = 0; a < 3; ++a)
        for (int b = 0; b < 3; ++b)
            hF.m[a][b] += gF[a] * gF[b] / tau;
    out.value = fmin - tau * std::log(sum);
    out.gradient = gF;
    out.hessian = hF;
    for (int a = 0; a < 3; ++a)
        for (int b = 0; b < 3; ++b)
            if (!std::isfinite(hF.m[a][b]))
            {
                if (error) *error = "non-finite posed Hessian";
                return false;
            }
    return true;
}

// ---------------------------------------------------------------------------
// Binding
// ---------------------------------------------------------------------------

SkinBinding::SkinBinding()
    : valid_(false), vertex_count_(0), bone_count_(0), tau_(0), scale_(0)
{
}

static bool parse_vertex_blend(const unsigned char *indices,
                               const unsigned char *weights, int bone_count,
                               VertexBlend &out, std::string *error)
{
    out = VertexBlend();
    int raw[4], wt[4], total = 0;
    for (int s = 0; s < 4; ++s)
    {
        int idx = int(indices[s]);
        int w = int(weights[s]);
        if (idx < 0 || idx >= bone_count)
        {
            if (error) *error = "blend slot references an illegal bone index";
            return false;
        }
        if (w > 255)
        {
            if (error) *error = "blend weight is out of range";
            return false;
        }
        if (w == 0) continue;
        raw[total] = idx;
        wt[total] = w;
        ++total;
    }
    if (total == 0)
    {
        if (error) *error = "vertex has no nonzero blend weight";
        return false;
    }
    int sum = 0;
    for (int s = 0; s < total; ++s) sum += wt[s];
    if (sum != 255)
    {
        if (error) *error = "vertex blend weights do not sum to 255";
        return false;
    }
    int merged = 0;
    for (int s = 0; s < total; ++s)
    {
        int found = -1;
        for (int q = 0; q < merged; ++q)
            if (out.bone[q] == raw[s]) { found = q; break; }
        if (found < 0)
        {
            out.bone[merged] = raw[s];
            out.weight[merged] = double(wt[s]) / 255.0;
            ++merged;
        }
        else out.weight[found] += double(wt[s]) / 255.0;
    }
    out.count = merged;
    return true;
}

static bool compute_bind_scale(const float *positions, int vertex_count,
                               double &scale, std::string *error)
{
    double lo[3], hi[3];
    for (int a = 0; a < 3; ++a)
    {
        lo[a] = std::numeric_limits<double>::infinity();
        hi[a] = -lo[a];
    }
    for (int v = 0; v < vertex_count; ++v)
    {
        for (int a = 0; a < 3; ++a)
        {
            double p = positions[3 * v + a];
            if (!std::isfinite(p))
            {
                if (error) *error = "bind positions contain non-finite values";
                return false;
            }
            lo[a] = std::min(lo[a], p);
            hi[a] = std::max(hi[a], p);
        }
    }
    double longest = 0;
    for (int a = 0; a < 3; ++a) longest = std::max(longest, hi[a] - lo[a]);
    if (!(longest > 0) || !std::isfinite(longest))
    {
        if (error) *error = "bind bounding box has no finite positive longest edge";
        return false;
    }
    scale = longest;
    return true;
}

bool bind_skin(const BindMesh &mesh, const FieldSamples *fields, int field_count,
               double tau, SkinBinding &out, std::string *error)
{
    if (error) error->clear();
    if (mesh.vertex_count <= 0 || mesh.bone_count <= 0)
    {
        if (error) *error = "empty bind mesh";
        return false;
    }
    if (!mesh.positions || !mesh.blend_indices || !mesh.blend_weights)
    {
        if (error) *error = "null bind mesh array";
        return false;
    }
    if (!(tau > 0) || !std::isfinite(tau))
    {
        if (error) *error = "tau must be finite and positive";
        return false;
    }
    if (field_count <= 0 || !fields)
    {
        if (error) *error = "at least one bone field is required";
        return false;
    }

    double scale = 0;
    if (!compute_bind_scale(mesh.positions, mesh.vertex_count, scale, error)) return false;

    std::vector<VertexBlend> blends((size_t(mesh.vertex_count)));
    for (int v = 0; v < mesh.vertex_count; ++v)
        if (!parse_vertex_blend(mesh.blend_indices + 4 * v,
                                mesh.blend_weights + 4 * v, mesh.bone_count,
                                blends[size_t(v)], error))
            return false;

    SkinBinding result;
    result.bone_count_ = mesh.bone_count;
    result.vertex_count_ = mesh.vertex_count;
    result.tau_ = tau;
    result.scale_ = scale;
    result.fields_.resize(size_t(field_count));
    std::vector<int> used(size_t(mesh.bone_count), 0);
    for (int f = 0; f < field_count; ++f)
    {
        const FieldSamples &src = fields[f];
        if (src.bone < 0 || src.bone >= mesh.bone_count)
        {
            if (error) *error = "field references an illegal bone index";
            return false;
        }
        if (used[size_t(src.bone)])
        {
            if (error) *error = "duplicate bone field";
            return false;
        }
        used[size_t(src.bone)] = 1;
        if (src.positions.size() % 3 != 0 || src.normals.size() != src.positions.size())
        {
            if (error) *error = "field sample arrays have inconsistent sizes";
            return false;
        }
        int count = int(src.positions.size() / 3);
        BoneField field;
        if (!fit_bone_field(src.positions.empty() ? 0 : &src.positions[0],
                            src.normals.empty() ? 0 : &src.normals[0],
                            count, scale, field, error))
            return false;
        result.fields_[size_t(f)].bone = src.bone;
        result.fields_[size_t(f)].field = field;
    }

    std::vector<Affine> identity((size_t(mesh.bone_count)));
    for (int b = 0; b < mesh.bone_count; ++b) identity[size_t(b)] = identity_affine();

    result.vertices_.resize(size_t(mesh.vertex_count));
    for (int v = 0; v < mesh.vertex_count; ++v)
    {
        SkinBinding::VertexData &vd = result.vertices_[static_cast<size_t>(v)];
        vd.position = Vec3(mesh.positions[3 * v], mesh.positions[3 * v + 1],
                           mesh.positions[3 * v + 2]);
        vd.blend = blends[size_t(v)];
        FieldValue fv;
        if (!posed_eval_full(result, identity, vd.position, tau, fv, 0, error))
            return false;
        vd.rest_value = fv.value;
    }

    result.valid_ = true;
    out = result;
    return true;
}

// ---------------------------------------------------------------------------
// Projection
// ---------------------------------------------------------------------------

namespace {

struct ProjectionResult
{
    Vec3 y;
    Vec3 q;
    double lambda = 0;
    Vec3 grad;
    Mat3 hess;
    std::vector<FieldStateData> fields;
    ProjectionResult() : lambda(0) {}
};

double residual_norm(const Vec3 &r1, double r2)
{
    return std::sqrt(dot(r1, r1) + r2 * r2);
}

bool kkt_solve(const Vec3 &g, const Mat3 &h, double lambda,
               const double rhs[4], double delta[4])
{
    std::vector<double> A(16, 0.0), b(4);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            A[size_t(i) * 4 + j] = (i == j ? 1.0 : 0.0) + lambda * h.m[i][j];
    for (int i = 0; i < 3; ++i)
    {
        A[size_t(i) * 4 + 3] = g[i];
        A[size_t(3) * 4 + i] = g[i];
    }
    for (int i = 0; i < 4; ++i) b[i] = rhs[i];
    std::vector<double> x;
    if (!solve_dense(A, b, 4, x)) return false;
    for (int i = 0; i < 4; ++i) delta[i] = x[size_t(i)];
    return true;
}

bool kkt_nonsingular(const Vec3 &g, const Mat3 &h, double lambda)
{
    double unit[4] = {1, 1, 1, 1};
    double d[4];
    return kkt_solve(g, h, lambda, unit, d);
}

bool basis_perp(const Vec3 &g, Vec3 &u, Vec3 &v, Vec3 &unit)
{
    double gn = length(g);
    if (!(gn > 0) || !std::isfinite(gn)) return false;
    unit = scale(g, 1.0 / gn);
    Vec3 axis(0, 0, 0);
    double ax = std::fabs(g.x), ay = std::fabs(g.y), az = std::fabs(g.z);
    if (ax <= ay && ax <= az) axis = Vec3(1, 0, 0);
    else if (ay <= az) axis = Vec3(0, 1, 0);
    else axis = Vec3(0, 0, 1);
    Vec3 t = cross(g, axis);
    double tl = length(t);
    if (!(tl > 0)) return false;
    u = scale(t, 1.0 / tl);
    v = cross(unit, u);
    return true;
}

bool tangent_positive(const Vec3 &g, const Mat3 &h, double lambda)
{
    Vec3 u, v, unit;
    if (!basis_perp(g, u, v, unit)) return false;
    Mat3 hl;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            hl.m[i][j] = (i == j ? 1.0 : 0.0) + lambda * h.m[i][j];
    double aaa = 0, abb = 0, bbb = 0;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
        {
            aaa += u[i] * hl.m[i][j] * u[j];
            abb += u[i] * hl.m[i][j] * v[j];
            bbb += v[i] * hl.m[i][j] * v[j];
        }
    double tr = aaa + bbb;
    double det = aaa * bbb - abb * abb;
    double hscale = std::fabs(aaa) + std::fabs(abb) + std::fabs(bbb);
    double eps = 1e-9 * maxd(1.0, hscale);
    return tr > eps && det > eps * eps && std::isfinite(tr) && std::isfinite(det);
}

struct InitialGuess
{
    Vec3 y;
    double lambda;
    InitialGuess() : lambda(0) {}
};

bool project_once(const SkinBinding &binding, const std::vector<Affine> &inverse,
                  double tau, const Vec3 &q, double c,
                  const ProjectionOptions &options, const InitialGuess &guess,
                  ProjectionResult &out, std::string *error)
{
    double radius = options.trust_radius;
    Vec3 y = guess.y;
    double lambda = guess.lambda;
    if (!(length(sub(y, q)) <= radius * (1.0 + 1e-12)))
    {
        if (error) *error = "projection start lies outside the trust radius";
        return false;
    }
    double best_res = std::numeric_limits<double>::infinity();
    Vec3 best_y = y;
    double best_lambda = lambda;
    bool converged = false;

    for (int iter = 0; iter < options.max_iterations; ++iter)
    {
        FieldValue fv;
        std::vector<FieldStateData> states;
        if (!posed_eval_full(binding, inverse, y, tau, fv, &states, error)) return false;
        Vec3 r1 = add(sub(y, q), scale(fv.gradient, lambda));
        double r2 = fv.value - c;
        double res = residual_norm(r1, r2);
        if (res < best_res)
        {
            best_res = res;
            best_y = y;
            best_lambda = lambda;
        }
        if (length(r1) <= 1e-11 * maxd(1.0, length(q)) &&
            std::fabs(r2) <= 1e-11 * maxd(1.0, std::fabs(c)))
        {
            converged = true;
            break;
        }


        double rhs[4] = {-r1.x, -r1.y, -r1.z, -r2};
        double delta[4];
        if (!kkt_solve(fv.gradient, fv.hessian, lambda, rhs, delta)) return false;
        Vec3 dy(delta[0], delta[1], delta[2]);
        double dl = delta[3];
        double step = length(dy);
        double remaining = radius - length(sub(y, q));
        if (!(remaining > 0)) return false;
        // Newton step plus a projection back onto the trust ball around q.
        if (step > 0)
        {
            double dist = length(sub(add(y, dy), q));
            if (dist > radius)
            {
                double allowed = 0.98 * radius - length(sub(y, q));
                if (!(allowed > 0)) allowed = 0.5 * remaining;
                double s = allowed / step;
                dy = scale(dy, s);
                dl *= s;
            }
        }
        double alpha = 1.0;
        bool accepted = false;
        Vec3 ny = y;
        double nl = lambda;
        for (int ls = 0; ls < 50; ++ls)
        {
            Vec3 ty = add(y, scale(dy, alpha));
            double tl = lambda + dl * alpha;
            if (length(sub(ty, q)) > radius) { alpha *= 0.5; continue; }
            FieldValue tfv;
            if (!posed_eval_full(binding, inverse, ty, tau, tfv, 0, error))
            {
                alpha *= 0.5;
                continue;
            }
            Vec3 tr1 = add(sub(ty, q), scale(tfv.gradient, tl));
            double tr2 = tfv.value - c;
            double tres = residual_norm(tr1, tr2);
            if (tres < res)
            {
                ny = ty;
                nl = tl;
                accepted = true;
                break;
            }
            alpha *= 0.25;
        }
        if (!accepted) break;
        y = ny;
        lambda = nl;
        if (!std::isfinite(y.x) || !std::isfinite(y.y) || !std::isfinite(y.z) ||
            !std::isfinite(lambda))
        {
            if (error) *error = "projection iterate became non-finite";
            return false;
        }
    }

    if (!converged)
    {
        // Accept a best iterate that already meets the published residual
        // tolerances; otherwise the projection genuinely failed.
        y = best_y;
        lambda = best_lambda;
    }

    FieldValue fv;
    std::vector<FieldStateData> states;
    if (!posed_eval_full(binding, inverse, y, tau, fv, &states, error)) return false;
    Vec3 r1 = add(sub(y, q), scale(fv.gradient, lambda));
    double r2 = fv.value - c;
    if (length(r1) > 1e-7 * maxd(1.0, length(q)))
    {
        if (error) *error = "projection position residual exceeds tolerance";
        return false;
    }
    if (std::fabs(r2) > 1e-8 * maxd(1.0, std::fabs(c)))
    {
        if (error) *error = "projection constraint residual exceeds tolerance";
        return false;
    }
    double gnorm = length(fv.gradient);
    if (!(gnorm > 1e-10) || !std::isfinite(gnorm))
    {
        if (error) *error = "constraint gradient is zero";
        return false;
    }
    if (!kkt_nonsingular(fv.gradient, fv.hessian, lambda))
    {
        if (error) *error = "projection KKT matrix is singular";
        return false;
    }
    if (!tangent_positive(fv.gradient, fv.hessian, lambda))
    {
        if (error) *error = "Lagrangian Hessian is not positive on the tangent plane";
        return false;
    }
    if (length(sub(y, q)) > radius * (1.0 + 1e-9))
    {
        if (error) *error = "projection exceeds the trust radius";
        return false;
    }
    out.y = y;
    out.q = q;
    out.lambda = lambda;
    out.grad = fv.gradient;
    out.hess = fv.hessian;
    out.fields = states;
    return true;
}

// Produce a first order (lambda = 0) feasible start by bracketing the level
// set along the constraint gradient direction.  This keeps Newton from drifting
// on badly scaled or strongly bent poses.  Returns false if no sign change is
// found within a reduced radius; the caller then falls back to q.
bool bracketed_start(const SkinBinding &binding, const std::vector<Affine> &inverse,
                     double tau, const Vec3 &q, double c,
                     const ProjectionOptions &options, InitialGuess &out)
{
    FieldValue fq;
    std::string ignored;
    if (!posed_eval_full(binding, inverse, q, tau, fq, 0, &ignored)) return false;
    double gnorm = length(fq.gradient);
    if (!(gnorm > 1e-12)) return false;
    Vec3 g = scale(fq.gradient, 1.0 / gnorm);
    double radius = options.trust_radius;
    double cabs = maxd(1.0, std::fabs(c));
    double r0 = fq.value - c;
    double cabs0 = maxd(1.0, std::fabs(c));
    // If q already sits (numerically) on the level set, it is the natural
    // strictly local minimum (lambda = 0); do not search past it.
    if (std::fabs(r0) <= 1e-12 * cabs0)
    {
        out.y = q;
        out.lambda = 0.0;
        return true;
    }
    bool bracketed = false;
    // Scan outward in both directions for a sign change of F - c and keep
    // the crossing nearest to q.
    double best_t = 0;
    for (int dir = 0; dir < 2; ++dir)
    {
        double sgn = dir == 0 ? 1.0 : -1.0;
        double prev = 0, fprev = r0;
        for (int i = 1; i <= 128; ++i)
        {
            double t = sgn * radius * double(i) / 128.0;
            if (std::fabs(t) > radius * 0.98) break;
            FieldValue f;
            if (!posed_eval_full(binding, inverse, add(q, scale(g, t)), tau, f, 0, &ignored))
                continue;
            double r = f.value - c;
            if (r * fprev < 0)
            {
                double lo_t = prev, hi_t = t, flo_t = fprev;
                // Refine this crossing with bisection.
                for (int it = 0; it < 80; ++it)
                {
                    double mid = 0.5 * (lo_t + hi_t);
                    FieldValue fm;
                    if (!posed_eval_full(binding, inverse, add(q, scale(g, mid)), tau, fm, 0, &ignored))
                        return false;
                    double rm = fm.value - c;
                    if (std::fabs(rm) <= 1e-12 * cabs) { lo_t = hi_t = mid; break; }
                    if (rm * flo_t > 0) { lo_t = mid; flo_t = rm; }
                    else hi_t = mid;
                    if (std::fabs(hi_t - lo_t) <= 1e-12 * radius) break;
                }
                double root = 0.5 * (lo_t + hi_t);
                if (!bracketed || std::fabs(root) < std::fabs(best_t))
                {
                    best_t = root;
                    bracketed = true;
                }
                break; // nearest crossing on this side
            }
            prev = t; fprev = r;
        }
    }
    if (!bracketed) return false;
    Vec3 y = add(q, scale(g, best_t));
    if (!(length(sub(y, q)) <= radius)) return false;
    out.y = y;
    out.lambda = 0.0;
    return true;
}

bool project_point(const SkinBinding &binding, const std::vector<Affine> &inverse,
                   double tau, const Vec3 &q, double c,
                   const ProjectionOptions &options, ProjectionResult &out,
                   std::string *error)
{
    InitialGuess first;
    first.y = q;
    first.lambda = 0.0;
    // Prefer a bracketed feasible start; fall back to q if the ray search fails.
    InitialGuess start;
    bool have_start = bracketed_start(binding, inverse, tau, q, c, options, start);
    std::string err_start;
    if (have_start)
    {
        ProjectionResult temp;
        if (project_once(binding, inverse, tau, q, c, options, start, temp, &err_start))
            out = temp;
        else
            have_start = false;
    }
    if (!have_start)
    {
        if (!project_once(binding, inverse, tau, q, c, options, first, out, error))
            return false;
    }

    double dist = length(sub(out.y, q));
    if (dist > 1e-9)
    {
        FieldValue fv;
        if (!posed_eval_full(binding, inverse, q, tau, fv, 0, error)) return false;
        Vec3 u, v, unit;
        if (basis_perp(fv.gradient, u, v, unit))
        {
            double dist_a = length(sub(out.y, q));
            double want_gap = 0.05 * maxd(1.0, options.trust_radius);
            Vec3 probes[3] = {scale(u, 0.5 * options.trust_radius),
                              scale(u, -0.5 * options.trust_radius),
                              scale(v, 0.5 * options.trust_radius)};
            for (int pi = 0; pi < 3; ++pi)
            {
                InitialGuess second;
                second.y = add(q, probes[pi]);
                second.lambda = 0.0;
                ProjectionResult other;
                std::string ignored;
                if (!project_once(binding, inverse, tau, q, c, options, second, other, &ignored))
                    continue;
                // `other` passed every local-minimum check inside project_once.
                // A competing branch must be a truly distinct point that is
                // strictly closer to q, since the nearest local solution is
                // what the projection promises.
                double dist_b = length(sub(other.y, q));
                if (length(sub(other.y, out.y)) > want_gap && dist_b < dist_a - 0.01 * maxd(1.0, options.trust_radius))
                {
                    if (error) *error = "multiple competing projection branches";
                    return false;
                }
            }
        }
    }
    return true;
}

} // namespace

// ---------------------------------------------------------------------------
// EvaluatedPose
// ---------------------------------------------------------------------------

EvaluatedPose::EvaluatedPose()
    : valid_(false), vertex_count_(0), bone_count_(0), tau_(0), binding_(0)
{
}

PaletteView EvaluatedPose::palette() const
{
    PaletteView pv;
    pv.bone_count = bone_count_;
    pv.matrices = palette_.empty() ? 0 : &palette_[0];
    return pv;
}

bool eval_posed_field(const SkinBinding &binding, const PaletteView &palette,
                      const Vec3 &x, FieldValue &out, std::string *error)
{
    if (error) error->clear();
    if (!binding.valid())
    {
        if (error) *error = "invalid binding";
        return false;
    }
    if (palette.bone_count != binding.bone_count() || !palette.matrices)
    {
        if (error) *error = "palette does not match the binding";
        return false;
    }
    std::vector<Affine> inverse((size_t(palette.bone_count)));
    for (int b = 0; b < palette.bone_count; ++b)
    {
        if (!affine_valid(palette.matrices[b]))
        {
            if (error) *error = "palette contains non-finite matrices";
            return false;
        }
        if (!affine_inverse(palette.matrices[b], inverse[size_t(b)]))
        {
            if (error) *error = "palette contains a singular matrix";
            return false;
        }
    }
    if (!std::isfinite(x.x) || !std::isfinite(x.y) || !std::isfinite(x.z))
    {
        if (error) *error = "non-finite field query point";
        return false;
    }
    return posed_eval_full(binding, inverse, x, binding.tau(), out, 0, error);
}

bool evaluate_pose(const SkinBinding &binding, const PaletteView &palette,
                   const ProjectionOptions &options, EvaluatedPose &out,
                   std::string *error)
{
    if (error) error->clear();
    if (!binding.valid())
    {
        if (error) *error = "invalid binding";
        return false;
    }
    if (!projection_options_valid(options))
    {
        if (error) *error = "illegal projection options";
        return false;
    }
    if (palette.bone_count != binding.bone_count() || !palette.matrices)
    {
        if (error) *error = "palette does not match the binding";
        return false;
    }
    std::vector<Affine> pal(static_cast<size_t>(palette.bone_count));
    std::vector<Affine> inverse(static_cast<size_t>(palette.bone_count));
    for (int b = 0; b < palette.bone_count; ++b)
    {
        if (!affine_valid(palette.matrices[b]))
        {
            if (error) *error = "palette contains non-finite matrices";
            return false;
        }
        pal[size_t(b)] = palette.matrices[b];
        if (!affine_inverse(pal[size_t(b)], inverse[size_t(b)]))
        {
            if (error) *error = "palette contains a singular or non-invertible matrix";
            return false;
        }
    }

    EvaluatedPose result;
    result.vertex_count_ = binding.vertex_count();
    result.bone_count_ = binding.bone_count();
    result.tau_ = binding.tau();
    result.binding_ = &binding;
    result.palette_ = pal;
    result.inverse_ = inverse;
    result.points_.resize(static_cast<size_t>(result.vertex_count_));

    double tau = binding.tau();
    for (int v = 0; v < result.vertex_count_; ++v)
    {
        const VertexBlend &blend = binding.blend(v);
        Vec3 p = binding.rest_position(v);
        Vec3 q;
        for (int k = 0; k < blend.count; ++k)
        {
            const Affine &M = pal[size_t(blend.bone[k])];
            q = add(q, scale(affine_point(M, p), blend.weight[k]));
        }
        if (!std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z))
        {
            if (error) *error = "non-finite LBS position";
            return false;
        }
        ProjectionResult pr;
        if (!project_point(binding, inverse, tau, q, binding.rest_value(v), options,
                           pr, error))
            return false;
        EvaluatedPose::Point &pt = result.points_[static_cast<size_t>(v)];
        pt.y = pr.y;
        pt.q = q;
        pt.lambda = pr.lambda;
        pt.grad = pr.grad;
        pt.hess = pr.hess;
        pt.ok = true;
        pt.fields.resize(size_t(pr.fields.size()));
        for (size_t f = 0; f < pr.fields.size(); ++f)
        {
            pt.fields[f].z = pr.fields[f].z;
            pt.fields[f].gz = pr.fields[f].gz;
            pt.fields[f].hz = pr.fields[f].hz;
            pt.fields[f].weight = pr.fields[f].weight;
        }
    }
    result.valid_ = true;
    out = result;
    return true;
}

bool EvaluatedPose::derivative(const Affine *dM, std::vector<Vec3> &dy,
                               std::string *error) const
{
    if (error) error->clear();
    if (!valid_)
    {
        if (error) *error = "invalid pose";
        return false;
    }
    if (!dM)
    {
        if (error) *error = "null matrix derivative array";
        return false;
    }
    const SkinBinding *binding = binding_;
    if (!binding)
    {
        if (error) *error = "pose has no binding";
        return false;
    }
    for (int b = 0; b < bone_count_; ++b)
        if (!affine_valid(dM[b]))
        {
            if (error) *error = "matrix derivative contains non-finite values";
            return false;
        }
    int field_count = binding->field_count();
    if (field_count <= 0)
    {
        if (error) *error = "binding has no fields";
        return false;
    }
    std::vector<Vec3> result(static_cast<size_t>(vertex_count_));
    for (int v = 0; v < vertex_count_; ++v)
    {
        const Point &pt = points_[size_t(v)];
        if (!pt.ok || int(pt.fields.size()) != field_count)
        {
            if (error) *error = "pose snapshot is incomplete";
            return false;
        }
        const VertexBlend &blend = binding->blend(v);
        Vec3 p = binding->rest_position(v);

        Vec3 dq;
        for (int k = 0; k < blend.count; ++k)
            dq = add(dq, scale(affine_point(dM[blend.bone[k]], p), blend.weight[k]));

        std::vector<double> df(static_cast<size_t>(field_count));
        std::vector<Vec3> dgy(static_cast<size_t>(field_count));
        double dF = 0.0;
        for (int f = 0; f < field_count; ++f)
        {
            int bone = binding->field_bone(f);
            const Affine &B = inverse_[size_t(bone)];
            const FieldState &st = pt.fields[size_t(f)];
            // dz = -B(dA z + dt) for M(eps)=M+eps dM
            Vec3 rhs = add(affine_linear(dM[bone], st.z),
                           Vec3(dM[bone].m[0][3], dM[bone].m[1][3], dM[bone].m[2][3]));
            Vec3 dz = scale(affine_linear(B, rhs), -1.0);
            double fdot = dot(st.gz, dz);
            df[size_t(f)] = fdot;
            dF += st.weight * fdot;
            Vec3 dgz = mat_vec(st.hz, dz);
            // dB = -B dA B; dgY = dB^T gz + B^T dgz
            double Bm[3][3], Am[3][3], t1[3][3], dBm[3][3];
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                {
                    Bm[i][j] = B.m[i][j];
                    Am[i][j] = dM[bone].m[i][j];
                }
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                {
                    double s = 0;
                    for (int k = 0; k < 3; ++k) s += Bm[i][k] * Am[k][j];
                    t1[i][j] = s;
                }
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                {
                    double s = 0;
                    for (int k = 0; k < 3; ++k) s += t1[i][k] * Bm[k][j];
                    dBm[i][j] = -s;
                }
            Vec3 dbTgz(dBm[0][0] * st.gz.x + dBm[1][0] * st.gz.y + dBm[2][0] * st.gz.z,
                       dBm[0][1] * st.gz.x + dBm[1][1] * st.gz.y + dBm[2][1] * st.gz.z,
                       dBm[0][2] * st.gz.x + dBm[1][2] * st.gz.y + dBm[2][2] * st.gz.z);
            dgy[size_t(f)] = add(dbTgz, affine_linear_transpose(B, dgz));
        }
        Vec3 dgrad;
        for (int f = 0; f < field_count; ++f)
        {
            const FieldState &st = pt.fields[size_t(f)];
            int bone = binding->field_bone(f);
            double dw = -(st.weight / tau_) * (df[size_t(f)] - dF);
            Vec3 gy = affine_linear_transpose(inverse_[size_t(bone)], st.gz);
            dgrad = add(dgrad, add(scale(gy, dw), scale(dgy[size_t(f)], st.weight)));
        }
        double rhs[4] = {dq.x - pt.lambda * dgrad.x,
                         dq.y - pt.lambda * dgrad.y,
                         dq.z - pt.lambda * dgrad.z,
                         -dF};
        double delta[4];
        if (!kkt_solve(pt.grad, pt.hess, pt.lambda, rhs, delta))
        {
            if (error) *error = "derivative KKT solve failed";
            return false;
        }
        result[size_t(v)] = Vec3(delta[0], delta[1], delta[2]);
        if (!std::isfinite(result[size_t(v)].x) || !std::isfinite(result[size_t(v)].y) ||
            !std::isfinite(result[size_t(v)].z))
        {
            if (error) *error = "non-finite derivative";
            return false;
        }
    }
    dy = result;
    return true;
}

// ---------------------------------------------------------------------------
// Production integration
// ---------------------------------------------------------------------------

namespace {

struct ModelState
{
    bool bound;
    bool enabled;
    double tau;
    ProjectionOptions options;
    SkinBinding binding;
    EvaluatedPose last;
    bool have_last;
    int fallback;
    std::string error;
    ModelState() : bound(false), enabled(false), tau(0), have_last(false), fallback(-1) {}
};

ModelState &model_state()
{
    static ModelState state;
    return state;
}

} // namespace

bool bind_model_fields(const float *positions, int vertex_count,
                       const unsigned char *blend_indices,
                       const unsigned char *blend_weights, int bone_count,
                       const FieldSamples *fields, int field_count,
                       double tau, const ProjectionOptions &options,
                       std::string *error)
{
    ModelState &state = model_state();
    if (error) error->clear();
    if (!projection_options_valid(options))
    {
        state.error = "illegal projection options";
        if (error) *error = state.error;
        return false;
    }
    BindMesh mesh;
    mesh.vertex_count = vertex_count;
    mesh.bone_count = bone_count;
    mesh.positions = positions;
    mesh.blend_indices = blend_indices;
    mesh.blend_weights = blend_weights;
    SkinBinding binding;
    std::string err;
    if (!bind_skin(mesh, fields, field_count, tau, binding, &err))
    {
        state.error = err;
        if (error) *error = err;
        return false;
    }
    state.binding = binding;
    state.tau = tau;
    state.options = options;
    state.bound = true;
    state.have_last = false;
    state.error.clear();
    return true;
}

void clear_model_fields()
{
    ModelState &state = model_state();
    state.bound = false;
    state.enabled = false;
    state.have_last = false;
    state.fallback = -1;
    state.binding = SkinBinding();
    state.error.clear();
}

bool set_model_fields_enabled(bool enabled)
{
    ModelState &state = model_state();
    if (enabled && !state.bound) return false;
    state.enabled = enabled;
    return true;
}

bool model_fields_enabled() { return model_state().enabled; }
bool model_fields_bound() { return model_state().bound; }

bool model_fields_options(ProjectionOptions &options)
{
    ModelState &state = model_state();
    if (!state.bound) return false;
    options = state.options;
    return true;
}

const SkinBinding *model_binding() { return model_state().bound ? &model_state().binding : 0; }

const EvaluatedPose *last_model_pose()
{
    ModelState &state = model_state();
    return state.have_last ? &state.last : 0;
}

int model_fields_fallback_count() { return model_state().fallback; }

const std::string &model_fields_error() { return model_state().error; }

// ---------------------------------------------------------------------------
// Direction frame rebuild
// ---------------------------------------------------------------------------

namespace {

struct FrameBuild
{
    std::vector<float> positions;
    std::vector<float> normals;
    std::vector<float> tangents;
    std::vector<float> bitangents;
    int fallback;
    FrameBuild() : fallback(0) {}
};

bool rebuild_frames(int vertex_count, const float *in_texcoords,
                    const float *in_tangents, const iqmtriangle *triangles,
                    int triangle_count, const std::vector<Vec3> &new_positions,
                    const float *lbs_normals, const float *lbs_tangents,
                    const float *lbs_bitangents, FrameBuild &out,
                    std::string *error)
{
    out.normals.resize(size_t(3 * vertex_count));
    out.tangents.resize(size_t(3 * vertex_count));
    out.bitangents.resize(size_t(3 * vertex_count));
    out.positions.resize(size_t(3 * vertex_count));
    for (int v = 0; v < vertex_count; ++v)
        for (int c = 0; c < 3; ++c)
        {
            out.positions[size_t(3 * v + c)] = float(new_positions[size_t(v)][c]);
            out.normals[size_t(3 * v + c)] = lbs_normals[3 * v + c];
            out.tangents[size_t(3 * v + c)] = lbs_tangents[3 * v + c];
            out.bitangents[size_t(3 * v + c)] = lbs_bitangents[3 * v + c];
        }
    if (!triangles || triangle_count <= 0 || !in_texcoords)
    {
        out.fallback = vertex_count;
        return true;
    }
    std::vector<Vec3> nacc((size_t(vertex_count)));
    std::vector<Vec3> tacc((size_t(vertex_count)));
    std::vector<char> has_uv(size_t(vertex_count), 0), has_face(size_t(vertex_count), 0);
    for (int t = 0; t < triangle_count; ++t)
    {
        int i0 = int(triangles[t].vertex[0]);
        int i1 = int(triangles[t].vertex[1]);
        int i2 = int(triangles[t].vertex[2]);
        if (i0 < 0 || i0 >= vertex_count || i1 < 0 || i1 >= vertex_count ||
            i2 < 0 || i2 >= vertex_count)
        {
            if (error) *error = "triangle references an illegal vertex";
            return false;
        }
        if (i0 == i1 || i1 == i2 || i0 == i2) continue;
        Vec3 p0 = new_positions[size_t(i0)];
        Vec3 p1 = new_positions[size_t(i1)];
        Vec3 p2 = new_positions[size_t(i2)];
        Vec3 e1 = sub(p1, p0);
        Vec3 e2 = sub(p2, p0);
        Vec3 cr = cross(e1, e2);
        double area2 = length(cr);
        if (!(area2 > 0) || !std::isfinite(area2)) continue;
        for (int k = 0; k < 3; ++k)
        {
            int vi = (k == 0 ? i0 : (k == 1 ? i1 : i2));
            nacc[size_t(vi)] = add(nacc[size_t(vi)], cr);
            has_face[size_t(vi)] = 1;
        }
        double uv0x = in_texcoords[2 * i0 + 0], uv0y = in_texcoords[2 * i0 + 1];
        double duv1x = in_texcoords[2 * i1 + 0] - uv0x;
        double duv1y = in_texcoords[2 * i1 + 1] - uv0y;
        double duv2x = in_texcoords[2 * i2 + 0] - uv0x;
        double duv2y = in_texcoords[2 * i2 + 1] - uv0y;
        if (!std::isfinite(duv1x) || !std::isfinite(duv1y) ||
            !std::isfinite(duv2x) || !std::isfinite(duv2y)) continue;
        double detuv = duv1x * duv2y - duv2x * duv1y;
        double uvscale = std::sqrt((duv1x * duv1x + duv1y * duv1y) *
                                   (duv2x * duv2x + duv2y * duv2y));
        if (!(std::fabs(detuv) > 1e-10 * maxd(1.0, uvscale))) continue;
        Vec3 T = scale(sub(scale(e1, duv2y), scale(e2, duv1y)), 1.0 / detuv);
        for (int k = 0; k < 3; ++k)
        {
            int vi = (k == 0 ? i0 : (k == 1 ? i1 : i2));
            tacc[size_t(vi)] = add(tacc[size_t(vi)], scale(T, area2));
            has_uv[size_t(vi)] = 1;
        }
    }
    int fallback = 0;
    for (int v = 0; v < vertex_count; ++v)
    {
        double sign_w = in_tangents ? double(in_tangents[4 * v + 3]) : 1.0;
        if (!has_face[size_t(v)] || !has_uv[size_t(v)])
        {
            ++fallback;
            continue;
        }
        Vec3 n = nacc[size_t(v)];
        double nl = length(n);
        if (!(nl > 0) || !std::isfinite(nl)) { ++fallback; continue; }
        n = scale(n, 1.0 / nl);
        Vec3 tv = tacc[size_t(v)];
        Vec3 t = sub(tv, scale(n, dot(n, tv)));
        double tl = length(t);
        if (!(tl > 0) || !std::isfinite(tl)) { ++fallback; continue; }
        t = scale(t, 1.0 / tl);
        Vec3 b = scale(cross(n, t), sign_w);
        for (int c = 0; c < 3; ++c)
        {
            out.normals[size_t(3 * v + c)] = float(n[c]);
            out.tangents[size_t(3 * v + c)] = float(t[c]);
            out.bitangents[size_t(3 * v + c)] = float(b[c]);
        }
    }
    out.fallback = fallback;
    return true;
}

} // namespace

bool apply_model_fields(const float *in_positions, int vertex_count,
                        const unsigned char *blend_indices,
                        const unsigned char *blend_weights,
                        const float *in_texcoords, const float *in_tangents,
                        const Matrix3x4 *outframe, int bone_count,
                        const iqmtriangle *triangles, int triangle_count,
                        float *out_positions, float *out_normals,
                        float *out_tangents, float *out_bitangents,
                        int *fallback_count, std::string *error)
{
    (void)in_positions;
    (void)blend_indices;
    (void)blend_weights;
    ModelState &state = model_state();
    if (error) error->clear();
    if (!state.bound)
    {
        state.error = "no field binding installed";
        if (error) *error = state.error;
        return false;
    }
    if (vertex_count != state.binding.vertex_count())
    {
        state.error = "vertex count does not match the binding";
        if (error) *error = state.error;
        return false;
    }
    if (bone_count != state.binding.bone_count())
    {
        state.error = "bone count does not match the binding";
        if (error) *error = state.error;
        return false;
    }
    if (!outframe || !out_positions || !out_normals || !out_tangents || !out_bitangents)
    {
        state.error = "null production array";
        if (error) *error = state.error;
        return false;
    }
    std::vector<Affine> palette((size_t(bone_count)));
    for (int b = 0; b < bone_count; ++b)
        palette[size_t(b)] = affine_from_matrix3x4(outframe[b]);
    PaletteView view;
    view.bone_count = bone_count;
    view.matrices = palette.empty() ? 0 : &palette[0];
    EvaluatedPose pose;
    std::string err;
    if (!evaluate_pose(state.binding, view, state.options, pose, &err))
    {
        state.error = err;
        if (error) *error = err;
        return false;
    }
    std::vector<Vec3> new_positions((size_t(vertex_count)));
    for (int v = 0; v < vertex_count; ++v) new_positions[size_t(v)] = pose.position(v);
    FrameBuild frames;
    if (!rebuild_frames(vertex_count, in_texcoords, in_tangents, triangles,
                        triangle_count, new_positions, out_normals, out_tangents,
                        out_bitangents, frames, &err))
    {
        state.error = err;
        if (error) *error = err;
        return false;
    }
    for (size_t i = 0; i < frames.positions.size(); ++i)
    {
        out_positions[i] = frames.positions[i];
        out_normals[i] = frames.normals[i];
        out_tangents[i] = frames.tangents[i];
        out_bitangents[i] = frames.bitangents[i];
    }
    state.fallback = frames.fallback;
    if (fallback_count) *fallback_count = frames.fallback;
    state.last = pose;
    state.have_last = true;
    state.error.clear();
    return true;
}

} // namespace implicit_skin
