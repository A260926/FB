#ifndef IQM_IMPLICIT_SKIN_H
#define IQM_IMPLICIT_SKIN_H

// Implicit-field correction for the IQM CPU skinning demo.
//
// For every participating bone the caller supplies 4..64 directed samples: a
// bind-space position p_i and a unit non-zero normal n_i.  A radial Hermite
// field f_j is fitted per bone with the r^5 kernel so that f_j(p_i)=0 and
// grad f_j(p_i)=n_i, using no polynomial or regularizing term.  The posed
// field is the temperature-softened minimum of all bone fields after pulling
// the query point back through the inverse of each bone's posed matrix.  The
// ordinary LBS position is then moved to the nearest local point of the level
// set, and an analytic implicit derivative propagates bone palette
// perturbations through that projected point.
//
// Only C++17 standard library facilities and the in-repo IQM demo declarations
// are used; there is no OpenGL or windowing dependency.

#include <cstddef>
#include <string>
#include <vector>

#include <cmath>

struct Matrix3x4;
struct iqmtriangle;

namespace implicit_skin {

struct Vec3
{
    double x, y, z;
    Vec3() : x(0), y(0), z(0) {}
    Vec3(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}
    double &operator[](int i) { return (&x)[i]; }
    double operator[](int i) const { return (&x)[i]; }
};

inline Vec3 add(const Vec3 &a, const Vec3 &b) { return Vec3(a.x + b.x, a.y + b.y, a.z + b.z); }
inline Vec3 sub(const Vec3 &a, const Vec3 &b) { return Vec3(a.x - b.x, a.y - b.y, a.z - b.z); }
inline Vec3 scale(const Vec3 &a, double s) { return Vec3(a.x * s, a.y * s, a.z * s); }
inline double dot(const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3 &a, const Vec3 &b)
{
    return Vec3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
inline double length(const Vec3 &a) { return std::sqrt(dot(a, a)); }

struct Mat3
{
    double m[3][3];
    Mat3();
};

inline Vec3 mat_vec(const Mat3 &a, const Vec3 &v)
{
    return Vec3(a.m[0][0] * v.x + a.m[0][1] * v.y + a.m[0][2] * v.z,
                a.m[1][0] * v.x + a.m[1][1] * v.y + a.m[1][2] * v.z,
                a.m[2][0] * v.x + a.m[2][1] * v.y + a.m[2][2] * v.z);
}
// Affine 3x4 matrix stored as three rows, matching demo::Matrix3x4's layout:
// row i is [L_i0 L_i1 L_i2 T_i]; the implied fourth homogeneous row is
// (0 0 0 1).
struct Affine
{
    double m[3][4];
    Affine();
};

Affine identity_affine();
Affine affine_from_matrix3x4(const Matrix3x4 &m);
bool affine_valid(const Affine &a);
bool affine_inverse(const Affine &a, Affine &out); // false when singular / non-finite
Vec3 affine_point(const Affine &a, const Vec3 &p); // apply to a homogeneous point
Vec3 affine_linear(const Affine &a, const Vec3 &p); // apply only the 3x3 part
Vec3 affine_linear_transpose(const Affine &a, const Vec3 &p); // (3x3)^T p

// ---------------------------------------------------------------------------
// Bone fields
// ---------------------------------------------------------------------------
//
// Queries take the original bind-space length unit and return the physical
// field (the normalization used internally is undone exactly):
//     f(x) = L * f_hat(x/L), grad f = grad f_hat, Hess f = Hess f_hat / L.

class BoneField
{
public:
    BoneField();

    bool valid() const { return valid_; }
    int sample_count() const { return int(positions_.size()); }
    double coordinate_scale() const { return scale_; }
    const Vec3 &sample_position(int i) const { return positions_[size_t(i)]; }
    const Vec3 &sample_normal(int i) const { return normals_[size_t(i)]; }
    const std::vector<double> &coefficients() const { return coefficients_; }

    double value(const Vec3 &x) const;
    Vec3 gradient(const Vec3 &x) const;
    Mat3 hessian(const Vec3 &x) const;
    void evaluate(const Vec3 &x, double &value, Vec3 &gradient, Mat3 &hessian) const;

private:
    bool valid_;
    double scale_;
    std::vector<Vec3> positions_;
    std::vector<Vec3> normals_;
    std::vector<Vec3> norm_pos_;
    std::vector<double> coefficients_; // 4 doubles per sample: alpha, beta

    friend bool fit_bone_field(const double *positions, const double *normals,
                               int sample_count, double coordinate_scale,
                               BoneField &out, std::string *error);
};

bool fit_bone_field(const double *positions, const double *normals,
                    int sample_count, double coordinate_scale,
                    BoneField &out, std::string *error);

struct FieldSamples
{
    int bone;                      // original IQM joint index
    std::vector<double> positions; // 3 * count, bind space
    std::vector<double> normals;   // 3 * count, unit normals
    FieldSamples() : bone(-1) {}
};

// ---------------------------------------------------------------------------
// Binding
// ---------------------------------------------------------------------------

struct ProjectionOptions
{
    double trust_radius;
    int max_iterations;
    ProjectionOptions() : trust_radius(0.0), max_iterations(0) {}
    ProjectionOptions(double radius, int iterations)
        : trust_radius(radius), max_iterations(iterations) {}
};
bool projection_options_valid(const ProjectionOptions &o);

struct BindMesh
{
    int vertex_count;
    int bone_count;
    const float *positions;             // 3 * vertex_count
    const unsigned char *blend_indices; // 4 * vertex_count
    const unsigned char *blend_weights; // 4 * vertex_count
    BindMesh()
        : vertex_count(0), bone_count(0), positions(0), blend_indices(0), blend_weights(0) {}
};

// Blending after zero-weight slots are dropped and duplicate bone slots merged.
struct VertexBlend
{
    int count;
    int bone[4];
    double weight[4]; // sums to 1
    VertexBlend() : count(0) {}
};

class SkinBinding
{
public:
    SkinBinding();

    bool valid() const { return valid_; }
    int vertex_count() const { return vertex_count_; }
    int bone_count() const { return bone_count_; }
    int field_count() const { return int(fields_.size()); }
    double tau() const { return tau_; }
    double coordinate_scale() const { return scale_; }

    int field_bone(int field_index) const { return fields_[size_t(field_index)].bone; }
    const BoneField &field(int field_index) const { return fields_[size_t(field_index)].field; }

    double rest_value(int vertex) const { return vertices_[size_t(vertex)].rest_value; }
    const Vec3 &rest_position(int vertex) const { return vertices_[size_t(vertex)].position; }
    const VertexBlend &blend(int vertex) const { return vertices_[size_t(vertex)].blend; }

private:
    bool valid_;
    int vertex_count_;
    int bone_count_;
    double tau_;
    double scale_;
    struct FieldRef
    {
        int bone;
        BoneField field;
        FieldRef() : bone(-1) {}
    };
    struct VertexData
    {
        Vec3 position;
        double rest_value;
        VertexBlend blend;
        VertexData() : rest_value(0) {}
    };
    std::vector<FieldRef> fields_;
    std::vector<VertexData> vertices_;

    friend bool bind_skin(const BindMesh &mesh, const FieldSamples *fields,
                          int field_count, double tau, SkinBinding &out,
                          std::string *error);
    friend class EvaluatedPose;
};

bool bind_skin(const BindMesh &mesh, const FieldSamples *fields, int field_count,
               double tau, SkinBinding &out, std::string *error);

// ---------------------------------------------------------------------------
// Posed field queries
// ---------------------------------------------------------------------------

struct PaletteView
{
    int bone_count;
    const Affine *matrices; // bone_count final matrices (already include inverse bind)
    PaletteView() : bone_count(0), matrices(0) {}
};

struct FieldValue
{
    double value;
    Vec3 gradient;
    Mat3 hessian;
    FieldValue() : value(0) {}
};

bool eval_posed_field(const SkinBinding &binding, const PaletteView &palette,
                      const Vec3 &x, FieldValue &out, std::string *error);

// A successful forward projection.  It owns a palette snapshot and every
// intermediate required by derivative(); changing or freeing the caller's
// palette afterwards does not affect queries.  y, lambda and derivatives are
// kept in double precision.
class EvaluatedPose
{
public:
    EvaluatedPose();

    bool valid() const { return valid_; }
    int vertex_count() const { return vertex_count_; }
    int bone_count() const { return bone_count_; }
    PaletteView palette() const;

    Vec3 position(int vertex) const { return points_[size_t(vertex)].y; }
    double lambda(int vertex) const { return points_[size_t(vertex)].lambda; }
    Vec3 lbs_position(int vertex) const { return points_[size_t(vertex)].q; }
    bool projected(int vertex) const { return points_[size_t(vertex)].ok; }

    // Analytic dy/depsilon for M_j(epsilon) = M_j + epsilon * dM_j.  `dM` has
    // bone_count entries.  `dy` is resized and filled on success and left
    // untouched on failure.  No forward projection is repeated.
    bool derivative(const Affine *dM, std::vector<Vec3> &dy, std::string *error) const;

    struct FieldState
    {
        Vec3 z;     // M_j^{-1} y
        Vec3 gz;    // grad f_j(z)
        Mat3 hz;    // Hess f_j(z)
        double weight; // softmax weight at the solution
        FieldState() : weight(0) {}
    };
    struct Point
    {
        Vec3 y;
        Vec3 q;
        Vec3 grad; // grad F(y,M)
        Mat3 hess; // Hess_xx F(y,M)
        double lambda;
        bool ok;
        std::vector<FieldState> fields;
        Point() : lambda(0), ok(false) {}
    };

private:
    bool valid_;
    int vertex_count_;
    int bone_count_;
    double tau_;
    const SkinBinding *binding_;
    std::vector<Affine> palette_; // snapshot
    std::vector<Affine> inverse_; // inverse snapshot
    std::vector<Point> points_;

    friend bool evaluate_pose(const SkinBinding &binding, const PaletteView &palette,
                              const ProjectionOptions &options,
                              EvaluatedPose &out, std::string *error);
};

bool evaluate_pose(const SkinBinding &binding, const PaletteView &palette,
                   const ProjectionOptions &options, EvaluatedPose &out,
                   std::string *error);

// ---------------------------------------------------------------------------
// Production integration used by animateiqm()
// ---------------------------------------------------------------------------
//
// bind_model_fields validates everything, fits the fields and only then
// replaces the installed binding.  On failure the previous binding, mode and
// outputs are preserved.  apply_model_fields computes the corrected frame into
// private storage and copies the float production arrays only on full success;
// on failure it leaves the LBS frame untouched.
//
// Note that the palette passed to evaluate_pose / apply_model_fields is the
// already generated outframe palette, which includes the inverse bind; it must
// not be multiplied again.  Any finite invertible affine palette is accepted,
// including non-rigid interpolated frames.

bool bind_model_fields(const float *positions, int vertex_count,
                       const unsigned char *blend_indices,
                       const unsigned char *blend_weights, int bone_count,
                       const FieldSamples *fields, int field_count,
                       double tau, const ProjectionOptions &options,
                       std::string *error);

void clear_model_fields();
bool set_model_fields_enabled(bool enabled);
bool model_fields_enabled();
bool model_fields_bound();
bool model_fields_options(ProjectionOptions &options);
const SkinBinding *model_binding();
const EvaluatedPose *last_model_pose();
// Number of vertices whose direction frame fell back to the LBS frame during
// the last successful apply_model_fields (no usable face or degenerate UV
// derivatives), or -1 before any successful frame.
int model_fields_fallback_count();

bool apply_model_fields(const float *in_positions, int vertex_count,
                        const unsigned char *blend_indices,
                        const unsigned char *blend_weights,
                        const float *in_texcoords,
                        const float *in_tangents,
                        const Matrix3x4 *outframe, int bone_count,
                        const iqmtriangle *triangles, int triangle_count,
                        float *out_positions, float *out_normals,
                        float *out_tangents, float *out_bitangents,
                        int *fallback_count, std::string *error);

const std::string &model_fields_error();

} // namespace implicit_skin

#endif
