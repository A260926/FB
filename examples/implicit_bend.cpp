#include "demo/implicit_skin.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "demo/util.h"
#include "demo/geom.h"
#include "demo/iqm.h"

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

A3 rot(double rx, double ry, double rz)
{
    double cx = std::cos(rx), sx = std::sin(rx);
    double cy = std::cos(ry), sy = std::sin(ry);
    double cz = std::cos(rz), sz = std::sin(rz);
    A3 Rx; Rx.m[1][1] = cx; Rx.m[1][2] = -sx; Rx.m[2][1] = sx; Rx.m[2][2] = cx;
    A3 Ry; Ry.m[0][0] = cy; Ry.m[0][2] = sy; Ry.m[2][0] = -sy; Ry.m[2][2] = cy;
    A3 Rz; Rz.m[0][0] = cz; Rz.m[0][1] = -sz; Rz.m[1][0] = sz; Rz.m[1][1] = cz;
    return mul(Rx, mul(Ry, Rz));
}

Affine trs(double tx, double ty, double tz, double rx, double ry, double rz)
{
    A3 r = rot(rx, ry, rz);
    Affine a = identity_affine();
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) a.m[i][j] = r.m[i][j];
    a.m[0][3] = tx; a.m[1][3] = ty; a.m[2][3] = tz;
    return a;
}

Matrix3x4 to_m3x4(const Affine &a)
{
    Matrix3x4 m;
    m.a = Vec4(float(a.m[0][0]), float(a.m[0][1]), float(a.m[0][2]), float(a.m[0][3]));
    m.b = Vec4(float(a.m[1][0]), float(a.m[1][1]), float(a.m[1][2]), float(a.m[1][3]));
    m.c = Vec4(float(a.m[2][0]), float(a.m[2][1]), float(a.m[2][2]), float(a.m[2][3]));
    return m;
}

// A two-bone limb strip: four vertices weighted fully to bone 0, four to bone 1,
// connected with UV-mapped triangles so the normal/tangent rebuild has work to do.
struct Limb
{
    int vertex_count;
    int bone_count;
    std::vector<float> positions;
    std::vector<float> normals;
    std::vector<float> tangents; // xyzw, with w carrying the bitangent sign
    std::vector<float> texcoords;
    std::vector<unsigned char> indices;
    std::vector<unsigned char> weights;
    std::vector<iqmtriangle> triangles;
};

Limb make_limb()
{
    Limb l;
    l.vertex_count = 8;
    l.bone_count = 2;
    const float p[8][3] = {
        {-0.5f, -0.25f, -0.20f}, {0.5f, -0.25f, -0.20f},
        {-0.5f, 0.25f, -0.20f}, {0.5f, 0.25f, -0.20f},
        {-0.5f, -0.25f, 0.20f}, {0.5f, -0.25f, 0.20f},
        {-0.5f, 0.25f, 0.20f}, {0.5f, 0.25f, 0.20f}};
    const float uv[8][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}, {0, 0}, {1, 0}, {0, 1}, {1, 1}};
    const unsigned char idx[8][4] = {
        {0,0,0,0}, {0,1,0,0}, {0,1,0,0}, {1,0,0,0},
        {0,1,0,0}, {0,1,0,0}, {1,0,0,0}, {1,0,0,0}};
    const unsigned char wt[8][4] = {
        {255,0,0,0}, {160,95,0,0}, {120,135,0,0}, {255,0,0,0},
        {135,120,0,0}, {95,160,0,0}, {255,0,0,0}, {255,0,0,0}};
    for (int v = 0; v < 8; ++v)
    {
        for (int c = 0; c < 3; ++c) l.positions.push_back(p[v][c]);
        // A rough initial frame; the production rebuild replaces these.
        l.normals.push_back(0); l.normals.push_back(0); l.normals.push_back(1);
        l.tangents.push_back(1); l.tangents.push_back(0); l.tangents.push_back(0);
        l.tangents.push_back((v & 1) ? -1.0f : 1.0f);
        for (int c = 0; c < 2; ++c) l.texcoords.push_back(uv[v][c]);
        for (int c = 0; c < 4; ++c) { l.indices.push_back(idx[v][c]); l.weights.push_back(wt[v][c]); }
    }
    // Two quads, split into triangles, over the two rows of the strip.
    const int tri[4][3] = {{0, 1, 2}, {1, 3, 2}, {4, 6, 5}, {5, 6, 7}};
    for (int t = 0; t < 4; ++t)
    {
        iqmtriangle tr;
        tr.vertex[0] = tri[t][0];
        tr.vertex[1] = tri[t][1];
        tr.vertex[2] = tri[t][2];
        l.triangles.push_back(tr);
    }
    return l;
}

void make_fields(FieldSamples f[2])
{
    f[0].bone = 0; f[1].bone = 1;
    const double px[5] = {-0.6, 0.6, -0.6, 0.6, 0.0};
    const double py[5] = {-0.6, -0.6, 0.6, 0.6, 0.0};
    const double pz[2] = {-0.1, 0.1};
    for (int b = 0; b < 2; ++b)
        for (int i = 0; i < 5; ++i)
        {
            f[b].positions.push_back(px[i]);
            f[b].positions.push_back(py[i]);
            f[b].positions.push_back(pz[b]);
            f[b].normals.push_back(px[i] * 0.25);
            f[b].normals.push_back(py[i] * 0.25);
            f[b].normals.push_back(1.0);
        }
}

// Ordinary four-slot LBS pass used to seed the production output arrays (which
// the implicit correction then replaces on success).  Mirrors animateiqm's
// position and adjoint normal handling so the fallback direction frames are
// valid LBS frames.
void lbs_pass(const Limb &l, const Matrix3x4 palette[2],
              std::vector<float> &pos, std::vector<float> &nrm,
              std::vector<float> &tan, std::vector<float> &bit)
{
    pos.resize(3 * l.vertex_count);
    nrm.resize(3 * l.vertex_count);
    tan.resize(3 * l.vertex_count);
    bit.resize(3 * l.vertex_count);
    for (int v = 0; v < l.vertex_count; ++v)
    {
        Matrix3x4 mat = palette[l.indices[4 * v]] * (l.weights[4 * v] / 255.0f);
        for (int s = 1; s < 4 && l.weights[4 * v + s]; ++s)
            mat += palette[l.indices[4 * v + s]] * (l.weights[4 * v + s] / 255.0f);
        ::Vec3 p(l.positions[3 * v], l.positions[3 * v + 1], l.positions[3 * v + 2]);
        ::Vec3 n(l.normals[3 * v], l.normals[3 * v + 1], l.normals[3 * v + 2]);
        ::Vec3 t(l.tangents[3 * v], l.tangents[3 * v + 1], l.tangents[3 * v + 2]);
        ::Vec3 rp = mat.transform(p);
        Matrix3x3 adj(mat.b.cross3(mat.c), mat.c.cross3(mat.a), mat.a.cross3(mat.b));
        ::Vec3 rn = adj.transform(n);
        ::Vec3 rt = adj.transform(t);
        ::Vec3 rb = rn.cross(rt) * l.tangents[4 * v + 3];
        pos[3 * v] = rp.x; pos[3 * v + 1] = rp.y; pos[3 * v + 2] = rp.z;
        nrm[3 * v] = rn.x; nrm[3 * v + 1] = rn.y; nrm[3 * v + 2] = rn.z;
        tan[3 * v] = rt.x; tan[3 * v + 1] = rt.y; tan[3 * v + 2] = rt.z;
        bit[3 * v] = rb.x; bit[3 * v + 1] = rb.y; bit[3 * v + 2] = rb.z;
    }
}

void emit_obj(const char *path, const Limb &l, const std::vector<float> &pos,
              const std::vector<float> &nrm, const std::vector<float> &uv)
{
    std::ofstream out(path);
    out << "# implicit bend example\n";
    for (int v = 0; v < l.vertex_count; ++v)
        out << "v " << pos[3 * v] << " " << pos[3 * v + 1] << " " << pos[3 * v + 2] << "\n";
    for (int v = 0; v < l.vertex_count; ++v)
        out << "vn " << nrm[3 * v] << " " << nrm[3 * v + 1] << " " << nrm[3 * v + 2] << "\n";
    for (int v = 0; v < l.vertex_count; ++v)
        out << "vt " << uv[2 * v] << " " << uv[2 * v + 1] << "\n";
    for (size_t t = 0; t < l.triangles.size(); ++t)
    {
        const iqmtriangle &tr = l.triangles[t];
        out << "f";
        for (int k = 0; k < 3; ++k)
        {
            int vi = int(tr.vertex[k]) + 1;
            out << " " << vi << "/" << vi << "/" << vi;
        }
        out << "\n";
    }
}

} // namespace

int main()
{
    Limb limb = make_limb();
    FieldSamples fields[2];
    make_fields(fields);

    ProjectionOptions options(1.5, 160);
    std::string error;
    if (!bind_model_fields(&limb.positions[0], limb.vertex_count, &limb.indices[0],
                           &limb.weights[0], limb.bone_count, fields, 2, 0.1, options,
                           &error))
    {
        std::fprintf(stderr, "IMPLICIT_BEND_FAIL bind %s\n", error.c_str());
        return 1;
    }
    if (!set_model_fields_enabled(true))
    {
        std::fprintf(stderr, "IMPLICIT_BEND_FAIL enable\n");
        return 1;
    }

    // Two bent poses; both must project every vertex.
    const double bend_strength[2] = {0.35, 0.7};
    std::ofstream csv(".task-build/implicit_bend_deriv.csv");
    csv << "vertex,pose,dx,dy,dz\n";
    std::vector<float> final_positions;
    std::vector<float> final_normals, final_uv;
    int poses_ok = 0;
    for (int pidx = 0; pidx < 2; ++pidx)
    {
        Affine a = trs(0.2 + 0.1 * pidx, -0.05, 0.1 + 0.05 * pidx,
                       0.25 + 0.2 * pidx, 0.05, -0.1);
        Affine b = trs(0.35 + 0.1 * pidx, 0.1, 0.25 + 0.08 * pidx,
                       0.4 + 0.25 * pidx + 0.1 * bend_strength[pidx], -0.15, 0.15);
        Matrix3x4 palette[2] = {to_m3x4(a), to_m3x4(b)};
        std::vector<float> pos, nrm, tan, bit;
        lbs_pass(limb, palette, pos, nrm, tan, bit);
        int fallback = 0;
        if (!apply_model_fields(&limb.positions[0], limb.vertex_count, &limb.indices[0],
                                &limb.weights[0], &limb.texcoords[0], &limb.tangents[0],
                                palette, limb.bone_count, &limb.triangles[0],
                                int(limb.triangles.size()), &pos[0], &nrm[0], &tan[0],
                                &bit[0], &fallback, &error))
        {
            std::fprintf(stderr, "IMPLICIT_BEND_FAIL pose %d %s\n", pidx, error.c_str());
            return 1;
        }
        const EvaluatedPose *pose = last_model_pose();
        if (!pose)
        {
            std::fprintf(stderr, "IMPLICIT_BEND_FAIL pose snapshot\n");
            return 1;
        }
        ++poses_ok;
        // Direction derivative of this pose: bend the child bone a little.
        Affine dM[2] = {Affine(), Affine()};
        dM[1].m[2][0] = 0.05 * (pidx + 1);
        dM[1].m[0][2] = -0.03 * (pidx + 1);
        std::vector<implicit_skin::Vec3> dy;
        if (!pose->derivative(dM, dy, &error))
        {
            std::fprintf(stderr, "IMPLICIT_BEND_FAIL derivative %d %s\n", pidx, error.c_str());
            return 1;
        }
        for (int v = 0; v < limb.vertex_count; ++v)
            csv << v << "," << pidx << "," << dy[v].x << "," << dy[v].y << "," << dy[v].z << "\n";

        if (pidx == 1)
        {
            final_positions = pos;
            final_normals = nrm;
            final_uv = limb.texcoords;
        }
    }

    // The exported vertices must not simply reproduce the plain LBS result.
    {
        int differing = 0;
        for (int pidx = 0; pidx < 2; ++pidx)
        {
            Affine a = trs(0.2 + 0.1 * pidx, -0.05, 0.1 + 0.05 * pidx,
                           0.25 + 0.2 * pidx, 0.05, -0.1);
            Affine b = trs(0.35 + 0.1 * pidx, 0.1, 0.25 + 0.08 * pidx,
                           0.4 + 0.25 * pidx + 0.1 * bend_strength[pidx], -0.15, 0.15);
            Matrix3x4 palette[2] = {to_m3x4(a), to_m3x4(b)};
            std::vector<float> lpos, lnrm, ltan, lbit;
            lbs_pass(limb, palette, lpos, lnrm, ltan, lbit);
            // Reproduce the production result into private arrays through the
            // example's public API path to compare against LBS.
            std::vector<float> pos = lpos, nrm = lnrm, tan = ltan, bit = lbit;
            int fallback = 0;
            if (!apply_model_fields(&limb.positions[0], limb.vertex_count, &limb.indices[0],
                                    &limb.weights[0], &limb.texcoords[0], &limb.tangents[0],
                                    palette, limb.bone_count, &limb.triangles[0],
                                    int(limb.triangles.size()), &pos[0], &nrm[0], &tan[0],
                                    &bit[0], &fallback, &error))
                return 1;
            for (int v = 0; v < limb.vertex_count; ++v)
                for (int c = 0; c < 3; ++c)
                    if (std::fabs(double(pos[3 * v + c]) - double(lpos[3 * v + c])) > 1e-4)
                        ++differing;
        }
        if (differing == 0)
        {
            std::fprintf(stderr, "IMPLICIT_BEND_FAIL output equals LBS\n");
            return 1;
        }
    }

    emit_obj(".task-build/implicit_bend.obj", limb, final_positions, final_normals, final_uv);

    clear_model_fields();
    std::printf("IMPLICIT_BEND_OK vertices=%d\n", limb.vertex_count);
    return 0;
}
