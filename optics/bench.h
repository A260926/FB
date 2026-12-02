#ifndef EDUPT_OPTICS_BENCH_H
#define EDUPT_OPTICS_BENCH_H

// Forward monochromatic beam tracing through uniaxial crystal boxes.
// The RGB path tracer in render.h is independent and remains available.
//
// Conventions (see task_support/crystal-contract.md):
//   fields use exp(i(k.x - omega*t)), c = mu = omega = 1
//   epsilon = no^2 I + (ne^2-no^2) a a^T, H = k x E,
//   S = 0.5 Re(E x conj(H)); a propagating ray advances along S/|S|.

#include <complex>
#include <string>
#include <vector>

#include "vec.h"
#include "sphere.h"

namespace edupt {
namespace optics {

using Complex = std::complex<double>;

struct CVector {
	Complex x, y, z;
	CVector(const Complex x_ = 0.0, const Complex y_ = 0.0, const Complex z_ = 0.0) :
		x(x_), y(y_), z(z_) {}
	CVector(const Vec &v) : x(v.x), y(v.y), z(v.z) {}
	Vec real_part() const { return Vec(x.real(), y.real(), z.real()); }
};

CVector operator+(const CVector &a, const CVector &b);
CVector operator-(const CVector &a, const CVector &b);
CVector operator*(const CVector &a, const Complex &s);
CVector operator*(const Complex &s, const CVector &a);
CVector operator*(const CVector &a, double s);
Complex dot(const CVector &a, const CVector &b);
CVector cross(const CVector &a, const CVector &b);
CVector conjugate(const CVector &a);
double norm(const CVector &a);
CVector normalized(const CVector &a);
Vec poynting(const Vec &k, const CVector &e);
Vec poynting(const CVector &k, const CVector &e);

// Homogeneous lossless medium. no == ne denotes isotropic glass/air;
// otherwise the material is uniaxial with unit director `axis`.
struct Material {
	double no, ne;
	Vec axis;

	bool isotropic() const { return no == ne; }
	static Material air() { return Material{1.0, 1.0, Vec(1.0, 0.0, 0.0)}; }
	static Material glass(const double n) { return Material{n, n, Vec(1.0, 0.0, 0.0)}; }
	static Material crystal(const double no_, const double ne_, const Vec &director) {
		return Material{no_, ne_, director};
	}
};

enum ModeKind {
	MODE_ORDINARY = 0,      // uniaxial ordinary eigenmode
	MODE_EXTRAORDINARY = 1, // uniaxial extraordinary eigenmode
	MODE_ISOTROPIC = 2      // combined polarizations in an isotropic medium
};

// A monochromatic plane wave carried by a ray branch.
struct PlaneWave {
	Vec position;
	Vec wave;       // real wave vector for a propagating wave
	CVector field;  // complex electric field, world coordinates
	int mode;       // ModeKind
};

// Rigid transformed box with positive half extents. The three axes are an
// orthonormal right-handed frame; local coordinate i is axis[i] . (p-origin).
struct CrystalBox {
	Vec origin;
	Vec axis[3];
	Vec half_extent;
	Material material;
};

// Finite rectangular detector living in air. `origin` is one rectangle
// corner; local_u = (p-origin) . u_dir spans [0, width*pixel_width) and
// local_v = (p-origin) . v_dir spans [0, height*pixel_height), half-open.
struct Detector {
	Vec origin;
	Vec u_dir, v_dir;       // unit world directions
	double pixel_width, pixel_height;
	int width, height;
};

struct BlackSphere {
	double radius;
	Vec position;
};

struct CrystalScene {
	std::vector<CrystalBox> boxes;
	std::vector<BlackSphere> spheres;
	Detector detector;
};

struct Beam {
	Vec position;
	Vec wave_vector;        // unit air wave vector
	CVector electric_field; // transverse, nonzero, sets polarization only
	double power;           // carried independently of field scaling
};

struct TraceConfig {
	int max_events;         // interfaces per history, 1..32
	int max_live_branches;  // 1..100000
	double min_power;       // branches below this (needing more work) go pending
};

struct InterfaceOutgoing {
	bool propagating;       // evanescent waves match fields but spawn no ray
	int side;               // 0 = reflected back into A, 1 = transmitted into B
	int mode;               // ModeKind
	Vec wave_vector;        // real wave vector (propagating waves)
	CVector wave_complex;   // full complex wave vector (evanescent waves)
	CVector field;          // solved outgoing electric field (with amplitude)
	double power_ratio;     // signed-normal-flux ratio relative to the incident wave
};

struct InterfaceSolution {
	bool ok;
	std::string diagnostic;
	double residual;        // relative tangential E/H boundary residual
	double reflectance;     // summed normal flux ratios on the A side
	double transmittance;   // summed normal flux ratios on the B side
	std::vector<InterfaceOutgoing> outgoing;
	InterfaceSolution() : ok(true), residual(0.0), reflectance(0.0), transmittance(0.0) {}
};

// Solve one planar interface. `normal` points from medium A to medium B.
// The incident wave must propagate toward the interface (S_inc . normal > 0).
InterfaceSolution solve_interface(const Material &a, const Material &b,
                                  const Vec &normal, const PlaneWave &incident);

struct EventRecord {
	long long history_id;
	int box_id;
	int face_id;            // 2*local_axis + (high_face ? 1 : 0)
	int mode_in;
	int mode_out;
	int side;               // 0 reflected, 1 transmitted
	Vec position;
	Vec normal;             // points from the incident medium to the other one
	Vec k_in;
	Vec k_out;
	CVector e_in;
	CVector e_out;
	Vec s_direction;        // normalized outgoing energy-flow direction
	double power_in;
	double power_out;
	double residual;
	double reflectance;
	double transmittance;
};

struct DetectorHit {
	long long history_id;
	int mode;               // most recent crystal eigenmode (lineage); isotropic
	                        // branches that never entered an anisotropic box
	                        // report MODE_ISOTROPIC
	Vec world_point;
	double local_u, local_v;
	double power;
};

struct TraceResult {
	bool ok;
	std::string diagnostic;
	double launch_power;
	double detected_power;
	double absorbed_power;
	double escaped_power;
	double pending_power;
	int width, height;
	std::vector<double> pixels;          // linear power, untouched by PPM exposure
	std::vector<EventRecord> events;
	std::vector<DetectorHit> detector_hits;
	TraceResult() :
		ok(true), launch_power(0.0), detected_power(0.0), absorbed_power(0.0),
		escaped_power(0.0), pending_power(0.0), width(0), height(0) {}
};

// Validate the scene/beam/config against the contract ranges. On failure
// returns false and no partial trace is published by trace_scene.
bool validate_scene(const CrystalScene &scene, const Beam &beam,
                    const TraceConfig &config, std::string *error);

// Deterministically trace every branch. Per-call state is fully local.
TraceResult trace_scene(const CrystalScene &scene, const Beam &beam,
                        const TraceConfig &config);

// Grayscale PPM: min(1, exposure*linear_power) then the existing gamma map.
// The linear pixel array is never modified by exposure mapping.
bool write_detector_ppm(const std::string &path, const TraceResult &result, double exposure);

} // namespace optics
} // namespace edupt

#endif
