// Crystal beam-tracing checks. Registered with the task_support C driver;
// this file defines no main(). All optics go through the public
// edupt::optics API in optics/bench.h.

#include "task_support/check.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "optics/bench.h"

using namespace edupt;
using namespace edupt::optics;

namespace {

constexpr double kPi = 3.14159265358979323846;

bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

Vec rotate_y(const Vec &v, double angle) {
	const double c = std::cos(angle), s = std::sin(angle);
	return Vec(c * v.x + s * v.z, v.y, -s * v.x + c * v.z);
}

CrystalBox make_plate(const Material &material, double thickness = 10.0,
                      double half_width = 20.0) {
	CrystalBox box;
	box.origin = Vec(0, 0, -thickness * 0.5);
	box.axis[0] = Vec(1, 0, 0);
	box.axis[1] = Vec(0, 1, 0);
	box.axis[2] = Vec(0, 0, 1);
	box.half_extent = Vec(half_width, half_width, thickness * 0.5);
	box.material = material;
	return box;
}

Detector make_detector(double z = -20.0, double pixel = 0.1, int n = 200) {
	Detector det;
	det.origin = Vec(-10, -10, z);
	det.u_dir = Vec(1, 0, 0);
	det.v_dir = Vec(0, 1, 0);
	det.pixel_width = pixel;
	det.pixel_height = pixel;
	det.width = n;
	det.height = n;
	return det;
}

Beam make_beam(const CVector &field, double power = 1.0, const Vec &k = Vec(0, 0, -1),
               const Vec &position = Vec(0, 0, 5)) {
	Beam beam;
	beam.position = position;
	beam.wave_vector = k;
	beam.electric_field = field;
	beam.power = power;
	return beam;
}

TraceConfig make_config() { return TraceConfig{32, 100000, 1e-12}; }

// Independent reconstruction of the tangential E/H boundary residual from
// the incident wave and every reported outgoing wave (evanescent included).
double independent_residual(const Vec &normal, const PlaneWave &incident,
                            const InterfaceSolution &sol) {
	const Vec n = normalize(normal);
	Vec ref = std::fabs(n.x) < 0.9 ? Vec(1, 0, 0) : Vec(0, 1, 0);
	const Vec t1 = normalize(cross(n, ref));
	const Vec t2 = cross(n, t1);
	CVector e_tot = incident.field;
	CVector h_tot = cross(CVector(incident.wave), incident.field);
	for (const InterfaceOutgoing &o : sol.outgoing) {
		// Evanescent waves carry the full complex wave vector; they must be
		// included for the tangential field match to close.
		const CVector k = o.propagating ? CVector(o.wave_vector) : o.wave_complex;
		e_tot = e_tot + o.field;
		h_tot = h_tot + cross(k, o.field);
	}
	const CVector inc_h = cross(CVector(incident.wave), incident.field);
	const double scale = std::sqrt(
		std::norm(dot(CVector(t1), incident.field)) +
		std::norm(dot(CVector(t2), incident.field)) +
		std::norm(dot(CVector(t1), inc_h)) +
		std::norm(dot(CVector(t2), inc_h)));
	const double mismatch = std::sqrt(
		std::norm(dot(CVector(t1), e_tot)) + std::norm(dot(CVector(t2), e_tot)) +
		std::norm(dot(CVector(t1), h_tot)) + std::norm(dot(CVector(t2), h_tot)));
	return mismatch / scale;
}

// Build an extraordinary crystal-side wave vector for the given conserved
// tangential component, choosing the root whose energy flow crosses toward +n.
Vec extraordinary_wave(const Material &m, const Vec &kt, const Vec &n) {
	auto mex = [&](const Vec &v) {
		const Vec proj = m.axis * dot(m.axis, v);
		return (v - proj) * (1.0 / (m.ne * m.ne)) + proj * (1.0 / (m.no * m.no));
	};
	const double A = dot(n, mex(n));
	const double B = dot(kt, mex(n));
	const double C = dot(kt, mex(kt));
	const double disc = B * B - A * (C - 1.0);
	const double s = std::sqrt(disc);
	for (double q : {(-B + s) / A, (-B - s) / A}) {
		const Vec k = kt + n * q;
		Vec d = m.axis - k * (dot(m.axis, k) / dot(k, k));
		d = normalize(d);
		const Vec e = normalize((d * (1.0 / (m.no * m.no)) +
		                         m.axis * ((1.0 / (m.ne * m.ne) - 1.0 / (m.no * m.no)) *
		                                   dot(m.axis, d))));
		if (dot(poynting(k, CVector(e)), n) > 0.0)
			return k;
	}
	return Vec();
}

Vec ordinary_wave(const Material &m, const Vec &kt, const Vec &n) {
	const double q = std::sqrt(m.no * m.no - dot(kt, kt));
	return kt + n * q;
}

CVector ordinary_field(const Material &m, const Vec &k) {
	Vec d = normalize(cross(m.axis, k));
	return CVector(normalize(d * (1.0 / (m.no * m.no))));
}

CVector extraordinary_field(const Material &m, const Vec &k) {
	Vec d = m.axis - k * (dot(m.axis, k) / dot(k, k));
	d = normalize(d);
	const Vec e = d * (1.0 / (m.no * m.no)) +
	              m.axis * ((1.0 / (m.ne * m.ne) - 1.0 / (m.no * m.no)) * dot(m.axis, d));
	return CVector(normalize(e));
}

// ---------------------------------------------------------------------------
// Interface group
// ---------------------------------------------------------------------------

int run_fresnel_isotropic() {
	const Material air = Material::air();
	const Material glass = Material::glass(1.5);
	const Vec n(0, 0, -1);
	// Normal incidence.
	{
		PlaneWave inc;
		inc.wave = Vec(0, 0, -1);
		inc.field = CVector(1, 0, 0);
		inc.mode = MODE_ISOTROPIC;
		const InterfaceSolution sol = solve_interface(air, glass, n, inc);
		const double r0 = (0.5 / 2.5) * (0.5 / 2.5);
		TASK_CHECK(sol.ok);
		TASK_CHECK(near(sol.reflectance, r0, 1e-10));
		TASK_CHECK(near(sol.transmittance, 1.0 - r0, 1e-10));
		TASK_CHECK(independent_residual(n, inc, sol) < 1e-8);
		TASK_CHECK(near(sol.reflectance + sol.transmittance, 1.0, 1e-12));
	}
	// Oblique s/p polarizations against textbook Fresnel coefficients.
	const double theta = 30.0 * kPi / 180.0;
	const Vec k(std::sin(theta), 0, -std::cos(theta));
	const double n1 = 1.0, n2 = 1.5;
	const double ct = std::sqrt(1.0 - (n1 / n2 * std::sin(theta)) *
	                                   (n1 / n2 * std::sin(theta)));
	const double ci = std::cos(theta);
	double rs = (n1 * ci - n2 * ct) / (n1 * ci + n2 * ct);
	rs *= rs;
	double rp = (n2 * ci - n1 * ct) / (n2 * ci + n1 * ct);
	rp *= rp;
	for (int pol = 0; pol < 2; ++pol) {
		PlaneWave inc;
		inc.wave = k;
		inc.field = pol == 0 ? CVector(0, 1, 0)
		                     : CVector(std::cos(theta), 0, std::sin(theta));
		inc.mode = MODE_ISOTROPIC;
		const InterfaceSolution sol = solve_interface(air, glass, n, inc);
		TASK_CHECK(sol.ok);
		TASK_CHECK(near(sol.reflectance, pol == 0 ? rs : rp, 1e-10));
		TASK_CHECK(near(sol.reflectance + sol.transmittance, 1.0, 1e-10));
		TASK_CHECK(independent_residual(n, inc, sol) < 1e-8);
	}
	return 0;
}

int run_maxwell_positive() {
	const Material air = Material::air();
	const Material crystal = Material::crystal(1.5, 1.7, normalize(Vec(1, 0, 1)));
	const Vec n(0, 0, -1);
	const double theta = 20.0 * kPi / 180.0;
	PlaneWave inc;
	inc.wave = Vec(std::sin(theta), 0, -std::cos(theta));
	inc.field = CVector(0, 1, 0);
	inc.mode = MODE_ISOTROPIC;
	const InterfaceSolution sol = solve_interface(air, crystal, n, inc);
	TASK_CHECK(sol.ok);
	TASK_CHECK(sol.residual < 1e-8);
	TASK_CHECK(independent_residual(n, inc, sol) < 1e-8);
	TASK_CHECK(near(sol.reflectance + sol.transmittance, 1.0, 1e-8));
	int transmitted = 0;
	for (const InterfaceOutgoing &o : sol.outgoing) {
		if (o.side != 1 || !o.propagating)
			continue;
		++transmitted;
		// Tangential wave vector is conserved on both branches.
		const Vec kt_inc = inc.wave - n * dot(inc.wave, n);
		const Vec kt_out = o.wave_vector - n * dot(o.wave_vector, n);
		TASK_CHECK((kt_out - kt_inc).length() < 1e-10);
		// A zero-amplitude branch (this polarization does not couple to the
		// extraordinary eigenmode) carries no energy; every excited branch
		// must flow away from the interface along +normal.
		if (norm(o.field) > 1e-20)
			TASK_CHECK(dot(poynting(o.wave_vector, o.field), n) > 0.0);
	}
	TASK_CHECK(transmitted == 2);
	return 0;
}

int run_negative_birefringence() {
	const Material air = Material::air();
	const Material crystal = Material::crystal(1.7, 1.5, normalize(Vec(1, 0, 1)));
	const Vec n(0, 0, -1);
	for (double theta : {0.0, 18.0 * kPi / 180.0}) {
		PlaneWave inc;
		inc.wave = Vec(std::sin(theta), 0, -std::cos(theta));
		// Equal s/p amplitudes, both transverse to the wave vector.
		inc.field = CVector(0, 1, 0) +
		            CVector(std::cos(theta), 0, std::sin(theta));
		inc.mode = MODE_ISOTROPIC;
		const InterfaceSolution sol = solve_interface(air, crystal, n, inc);
		TASK_CHECK(sol.ok);
		TASK_CHECK(independent_residual(n, inc, sol) < 1e-8);
		TASK_CHECK(near(sol.reflectance + sol.transmittance, 1.0, 1e-8));
	}
	// Negative uniaxial: the extraordinary energy flow walks the other way.
	PlaneWave inc;
	inc.wave = Vec(0, 0, -1);
	inc.field = CVector(1, 0, 0);
	inc.mode = MODE_ISOTROPIC;
	const InterfaceSolution sol = solve_interface(air, crystal, n, inc);
	TASK_CHECK(sol.ok);
	for (const InterfaceOutgoing &o : sol.outgoing) {
		if (o.side == 1 && o.propagating && o.mode == MODE_EXTRAORDINARY) {
			const Vec s = normalize(poynting(o.wave_vector, o.field));
			TASK_CHECK(s.x > 0.0);
		}
	}
	return 0;
}

int run_crystal_side_incidence() {
	const Material crystal = Material::crystal(1.5, 1.7, normalize(Vec(1, 0, 1)));
	const Material air = Material::air();
	const Vec n(0, 0, 1); // normal points from crystal to air
	const Vec kt(0.3, 0, 0);
	for (int mode = 0; mode < 2; ++mode) {
		PlaneWave inc;
		inc.wave = mode == MODE_ORDINARY ? ordinary_wave(crystal, kt, n)
		                                 : extraordinary_wave(crystal, kt, n);
		inc.field = mode == MODE_ORDINARY ? ordinary_field(crystal, inc.wave)
		                                  : extraordinary_field(crystal, inc.wave);
		inc.mode = mode;
		TASK_CHECK(dot(poynting(inc.wave, inc.field), n) > 0.0);
		const InterfaceSolution sol = solve_interface(crystal, air, n, inc);
		TASK_CHECK(sol.ok);
		TASK_CHECK(independent_residual(n, inc, sol) < 1e-8);
		TASK_CHECK(near(sol.reflectance + sol.transmittance, 1.0, 1e-8));
		for (const InterfaceOutgoing &o : sol.outgoing) {
			if (!o.propagating)
				continue;
			const Vec kt_out = o.wave_vector - n * dot(o.wave_vector, n);
			TASK_CHECK((kt_out - kt).length() < 1e-10);
		}
	}
	return 0;
}

int run_rotated_axis() {
	const Material air = Material::air();
	const Material crystal = Material::crystal(1.5, 1.7, normalize(Vec(0, 1, 1)));
	const Vec n(0, 0, -1);
	PlaneWave inc;
	inc.wave = Vec(0, 0, -1);
	inc.field = CVector(1, 1, 0);
	inc.mode = MODE_ISOTROPIC;
	const InterfaceSolution sol = solve_interface(air, crystal, n, inc);
	TASK_CHECK(sol.ok);
	TASK_CHECK(independent_residual(n, inc, sol) < 1e-8);
	TASK_CHECK(near(sol.reflectance + sol.transmittance, 1.0, 1e-8));
	Vec s_ord, s_ex;
	int found = 0;
	for (const InterfaceOutgoing &o : sol.outgoing) {
		if (o.side != 1 || !o.propagating)
			continue;
		const Vec s = normalize(poynting(o.wave_vector, o.field));
		if (o.mode == MODE_ORDINARY)
			s_ord = s;
		if (o.mode == MODE_EXTRAORDINARY)
			s_ex = s;
		++found;
	}
	TASK_CHECK(found == 2);
	// At normal incidence the two k vectors stay parallel while the energy
	// flow directions already separate: the domain rule must use S/|S|.
	const double walk_off = std::acos(std::max(-1.0, std::min(1.0, dot(s_ord, s_ex))));
	TASK_CHECK(walk_off >= 1e-5);
	return 0;
}

int run_total_reflection() {
	const Material glass = Material::glass(1.5);
	const Material air = Material::air();
	const Vec n(0, 0, -1);
	const double theta = 60.0 * kPi / 180.0;
	PlaneWave inc;
	inc.wave = Vec(1.5 * std::sin(theta), 0, -1.5 * std::cos(theta));
	inc.field = CVector(0, 1, 0);
	inc.mode = MODE_ISOTROPIC;
	const InterfaceSolution sol = solve_interface(glass, air, n, inc);
	TASK_CHECK(sol.ok);
	TASK_CHECK(independent_residual(n, inc, sol) < 1e-8);
	TASK_CHECK(near(sol.reflectance, 1.0, 1e-10));
	TASK_CHECK(near(sol.transmittance, 0.0, 1e-10));
	bool saw_evanescent = false;
	for (const InterfaceOutgoing &o : sol.outgoing) {
		if (o.side == 1) {
			TASK_CHECK(!o.propagating);
			TASK_CHECK(o.power_ratio == 0.0);
			saw_evanescent = true;
		}
	}
	TASK_CHECK(saw_evanescent);
	// The same geometry below the critical angle transmits normally.
	const double theta2 = 30.0 * kPi / 180.0;
	PlaneWave inc2;
	inc2.wave = Vec(1.5 * std::sin(theta2), 0, -1.5 * std::cos(theta2));
	inc2.field = CVector(0, 1, 0);
	inc2.mode = MODE_ISOTROPIC;
	const InterfaceSolution sol2 = solve_interface(glass, air, n, inc2);
	TASK_CHECK(sol2.ok);
	TASK_CHECK(sol2.transmittance > 0.0);
	return 0;
}

int run_tangential_matching() {
	const Material air = Material::air();
	const Material crystal = Material::crystal(1.6, 1.45, normalize(Vec(1, 1, 2)));
	const Vec n = normalize(Vec(0.2, 0.0, -1.0));
	const Vec k = normalize(Vec(0.3, 0.4, -1.0));
	PlaneWave inc;
	inc.wave = k;
	Vec e = Vec(1, 0, 0) - k * dot(Vec(1, 0, 0), k);
	inc.field = CVector(normalize(e));
	inc.mode = MODE_ISOTROPIC;
	const InterfaceSolution sol = solve_interface(air, crystal, n, inc);
	TASK_CHECK(sol.ok);
	TASK_CHECK(independent_residual(n, inc, sol) < 1e-8);
	const Vec kt_inc = inc.wave - n * dot(inc.wave, n);
	for (const InterfaceOutgoing &o : sol.outgoing) {
		if (!o.propagating)
			continue;
		const Vec kt_out = o.wave_vector - n * dot(o.wave_vector, n);
		TASK_CHECK((kt_out - kt_inc).length() < 1e-9);
	}
	TASK_CHECK(near(sol.reflectance + sol.transmittance, 1.0, 1e-8));
	return 0;
}

// ---------------------------------------------------------------------------
// Transport group
// ---------------------------------------------------------------------------

int run_branch_identities() {
	CrystalScene scene;
	scene.boxes.push_back(
		make_plate(Material::crystal(1.5, 1.7, normalize(Vec(1, 0, 1)))));
	scene.detector = make_detector();
	const TraceResult r = trace_scene(scene, make_beam(CVector(1, 1, 0)), make_config());
	TASK_CHECK(r.ok);
	bool saw_ordinary = false, saw_extra = false, saw_reflection = false;
	for (const EventRecord &e : r.events) {
		if (e.mode_out == MODE_ORDINARY)
			saw_ordinary = true;
		if (e.mode_out == MODE_EXTRAORDINARY)
			saw_extra = true;
		if (e.side == 0)
			saw_reflection = true;
		// A transmission flips the medium; the record carries k, E and flux.
		if (e.side == 1)
			TASK_CHECK(e.power_out > 0.0 && (e.k_out - e.k_in).length_squared() >= 0.0);
		TASK_CHECK(e.residual < 1e-8);
		TASK_CHECK(near(e.reflectance + e.transmittance, 1.0, 1e-8));
	}
	TASK_CHECK(saw_ordinary && saw_extra && saw_reflection);
	TASK_CHECK(near(r.detected_power + r.absorbed_power + r.escaped_power +
	                    r.pending_power,
	                r.launch_power, 1e-8));
	return 0;
}

int run_side_exit() {
	const double angle = 40.0 * kPi / 180.0;
	CrystalBox box;
	box.origin = Vec(0, 0, -5);
	box.axis[0] = rotate_y(Vec(1, 0, 0), angle);
	box.axis[1] = Vec(0, 1, 0);
	box.axis[2] = rotate_y(Vec(0, 0, 1), angle);
	// Narrow slab: the walk-off plus the rotated frame make the extraordinary
	// branch reach a local-axis-0 side face before either local-axis-2 face.
	box.half_extent = Vec(3.0, 20.0, 5.0);
	box.material =
		Material::crystal(1.5, 1.7, normalize(rotate_y(Vec(1, 0, 1), angle)));
	Detector det;
	det.origin = Vec(-30, -30, -40);
	det.u_dir = Vec(1, 0, 0);
	det.v_dir = Vec(0, 1, 0);
	det.pixel_width = 0.2;
	det.pixel_height = 0.2;
	det.width = 300;
	det.height = 300;
	CrystalScene scene;
	scene.boxes.push_back(box);
	scene.detector = det;
	const TraceResult r = trace_scene(scene, make_beam(CVector(1, 0, 0)), make_config());
	TASK_CHECK(r.ok);
	bool side_face = false;
	for (const EventRecord &e : r.events)
		if (e.face_id == 0 || e.face_id == 1)
			side_face = true;
	TASK_CHECK(side_face);
	TASK_CHECK(!r.detector_hits.empty());
	TASK_CHECK(near(r.detected_power + r.escaped_power + r.pending_power,
	                r.launch_power, 1e-8));
	return 0;
}

int run_sphere_blocks() {
	CrystalScene scene;
	scene.boxes.push_back(make_plate(Material::glass(1.5)));
	scene.spheres.push_back(BlackSphere{2.0, Vec(0, 0, -15)});
	scene.detector = make_detector();
	const TraceResult r = trace_scene(scene, make_beam(CVector(1, 0, 0)), make_config());
	TASK_CHECK(r.ok);
	TASK_CHECK(r.detected_power == 0.0);
	TASK_CHECK(r.detector_hits.empty());
	// Every forward-going fraction reaches the sphere. With per-interface
	// R = 0.04, T = 0.96 the total forward transmission sums the geometric
	// series of internal round trips: T^2/(1-R^2) = 0.9230769...
	const double r0 = 0.04, t0 = 0.96;
	TASK_CHECK(near(r.absorbed_power, t0 * t0 / (1.0 - r0 * r0), 1e-6));
	TASK_CHECK(r.escaped_power > 0.0);
	TASK_CHECK(near(r.absorbed_power + r.escaped_power + r.pending_power,
	                r.launch_power, 1e-8));
	return 0;
}

int run_event_budget() {
	CrystalScene scene;
	scene.boxes.push_back(make_plate(Material::glass(1.5)));
	scene.detector = make_detector();
	TraceConfig cfg = make_config();
	cfg.max_events = 1;
	const TraceResult r = trace_scene(scene, make_beam(CVector(1, 0, 0)), cfg);
	TASK_CHECK(r.ok);
	TASK_CHECK(r.pending_power > 0.0);
	// Every recorded event happened at one of the two entry/exit interfaces.
	for (const EventRecord &e : r.events)
		TASK_CHECK(e.box_id == 0);
	TASK_CHECK(near(r.detected_power + r.escaped_power + r.pending_power,
	                r.launch_power, 1e-8));
	return 0;
}

int run_storage_budget() {
	CrystalScene scene;
	scene.boxes.push_back(
		make_plate(Material::crystal(1.5, 1.7, normalize(Vec(1, 0, 1)))));
	scene.detector = make_detector();
	TraceConfig cfg = make_config();
	cfg.max_live_branches = 2; // first interface emits three children
	const TraceResult r = trace_scene(scene, make_beam(CVector(1, 1, 0)), cfg);
	TASK_CHECK(!r.ok);
	TASK_CHECK(r.pending_power > 0.0);
	TASK_CHECK(near(r.detected_power + r.absorbed_power + r.escaped_power +
	                    r.pending_power,
	                r.launch_power, 1e-8));
	return 0;
}

int run_escape() {
	CrystalScene scene;
	scene.boxes.push_back(make_plate(Material::glass(1.5)));
	scene.detector = make_detector();
	const TraceResult r =
		trace_scene(scene, make_beam(CVector(0, 1, 0), 1.0, Vec(0, 0, -1),
	                            Vec(30, 0, 5)),
		            make_config());
	TASK_CHECK(r.ok);
	TASK_CHECK(near(r.escaped_power, r.launch_power, 1e-12));
	TASK_CHECK(r.detected_power == 0.0 && r.absorbed_power == 0.0);
	TASK_CHECK(r.events.empty());
	return 0;
}

int run_edge_unresolved() {
	CrystalBox box = make_plate(Material::glass(1.5), 10.0, 1.0);
	CrystalScene scene;
	scene.boxes.push_back(box);
	scene.detector = make_detector();
	const Vec k = normalize(Vec(-4, 0, -5));
	const TraceResult r =
		trace_scene(scene, make_beam(CVector(0, 1, 0), 1.0, k, Vec(5, 0, 5)),
		            make_config());
	TASK_CHECK(!r.ok);
	TASK_CHECK(r.diagnostic.find("edge") != std::string::npos);
	TASK_CHECK(near(r.detected_power + r.absorbed_power + r.escaped_power +
	                    r.pending_power,
	                r.launch_power, 1e-8));
	return 0;
}

// ---------------------------------------------------------------------------
// Detector group (also the no-window crystal double-image demonstration)
// ---------------------------------------------------------------------------

int run_double_image() {
	CrystalScene scene;
	scene.boxes.push_back(
		make_plate(Material::crystal(1.5, 1.7, normalize(Vec(1, 0, 1)))));
	scene.detector = make_detector();
	const TraceResult r = trace_scene(scene, make_beam(CVector(1, 1, 0)), make_config());
	TASK_CHECK(r.ok);
	const double expected_walkoff = 1.24513618677043;
	double ordinary_x = 0.0, extra_x = 0.0;
	double ordinary_p = 0.0, extra_p = 0.0;
	for (const DetectorHit &h : r.detector_hits) {
		const double world_x = scene.detector.origin.x + h.local_u;
		if (h.mode == MODE_ORDINARY) {
			ordinary_x = world_x;
			ordinary_p += h.power;
		} else if (h.mode == MODE_EXTRAORDINARY) {
			extra_x = world_x;
			extra_p += h.power;
		}
	}
	TASK_CHECK(near(ordinary_x, 0.0, 1e-6));
	TASK_CHECK(near(extra_x, -expected_walkoff, 1e-6));
	TASK_CHECK(ordinary_p > 0.0 && extra_p > 0.0);
	// Exactly two detector pixels are lit: floor((10)/.1)=100 and
	// floor((10-1.245136...)/.1)=87, both on row floor(10/.1)=100.
	int lit = 0;
	for (double p : r.pixels)
		if (p > 0.0)
			++lit;
	TASK_CHECK(lit == 2);
	TASK_CHECK(r.pixels[100 * r.width + 100] > 0.0);
	TASK_CHECK(r.pixels[100 * r.width + 87] > 0.0);
	TASK_CHECK(near(r.pixels[100 * r.width + 100], ordinary_p, 1e-12));
	TASK_CHECK(near(r.pixels[100 * r.width + 87], extra_p, 1e-12));
	TASK_CHECK(write_detector_ppm(".task-build/crystal.ppm", r, 1.0));
	std::printf("CRYSTAL_DEMO normal_incidence ordinary_x=%.12f extraordinary_x=%.12f "
	            "ordinary_power=%.10f extraordinary_power=%.10f\n",
	            ordinary_x, extra_x, ordinary_p, extra_p);
	return 0;
}

int run_polarization_power() {
	CrystalScene scene;
	scene.boxes.push_back(
		make_plate(Material::crystal(1.5, 1.7, normalize(Vec(1, 0, 1)))));
	scene.detector = make_detector();
	const TraceConfig cfg = make_config();
	const TraceResult r_y = trace_scene(scene, make_beam(CVector(0, 1, 0)), cfg);
	const TraceResult r_x = trace_scene(scene, make_beam(CVector(1, 0, 0)), cfg);
	const TraceResult r_mix =
		trace_scene(scene, make_beam(CVector(1, 1, 0) * (1.0 / std::sqrt(2.0))), cfg);
	TASK_CHECK(r_y.ok && r_x.ok && r_mix.ok);
	auto mode_power = [](const TraceResult &r, int mode) {
		double total = 0.0;
		for (const DetectorHit &h : r.detector_hits)
			if (h.mode == mode)
				total += h.power;
		return total;
	};
	TASK_CHECK(mode_power(r_y, MODE_EXTRAORDINARY) == 0.0);
	TASK_CHECK(mode_power(r_x, MODE_ORDINARY) == 0.0);
	TASK_CHECK(mode_power(r_y, MODE_ORDINARY) > 0.0);
	TASK_CHECK(mode_power(r_x, MODE_EXTRAORDINARY) > 0.0);
	// Linearity of the incoherent history sum for equal incident flux.
	const double mix_ord = mode_power(r_mix, MODE_ORDINARY);
	const double mix_ex = mode_power(r_mix, MODE_EXTRAORDINARY);
	TASK_CHECK(near(mix_ord, 0.5 * mode_power(r_y, MODE_ORDINARY), 1e-10));
	TASK_CHECK(near(mix_ex, 0.5 * mode_power(r_x, MODE_EXTRAORDINARY), 1e-10));
	// Rotating the polarization swaps the two image powers.
	const double angle = 30.0 * kPi / 180.0;
	const TraceResult r_rot = trace_scene(
		scene, make_beam(CVector(std::cos(angle), std::sin(angle), 0.0)), cfg);
	TASK_CHECK(r_rot.ok);
	TASK_CHECK(near(mode_power(r_rot, MODE_ORDINARY) / mode_power(r_rot, MODE_EXTRAORDINARY),
	                mode_power(r_y, MODE_ORDINARY) / mode_power(r_x, MODE_EXTRAORDINARY) *
	                    (std::sin(angle) * std::sin(angle)) /
	                    (std::cos(angle) * std::cos(angle)),
	                1e-6));
	return 0;
}

int run_whole_scene_rotation() {
	const double angle = 40.0 * kPi / 180.0;
	CrystalBox box;
	box.origin = Vec(0, 0, -5);
	box.axis[0] = rotate_y(Vec(1, 0, 0), angle);
	box.axis[1] = Vec(0, 1, 0);
	box.axis[2] = rotate_y(Vec(0, 0, 1), angle);
	box.half_extent = Vec(3.0, 20.0, 5.0);
	box.material =
		Material::crystal(1.5, 1.7, normalize(rotate_y(Vec(1, 0, 1), angle)));
	Detector det;
	det.origin = Vec(-30, -30, -40);
	det.u_dir = Vec(1, 0, 0);
	det.v_dir = Vec(0, 1, 0);
	det.pixel_width = 0.2;
	det.pixel_height = 0.2;
	det.width = 300;
	det.height = 300;
	CrystalScene scene;
	scene.boxes.push_back(box);
	// The occluder undergoes the same rigid rotation as the crystal frame, so
	// it sits on the side-face outgoing branch after the branches change.
	const Vec sphere_base(8.72208, 0.0, -5.73538);
	scene.spheres.push_back(BlackSphere{1.5, rotate_y(sphere_base, angle)});
	scene.detector = det;
	const TraceResult r = trace_scene(scene, make_beam(CVector(1, 1, 0)), make_config());
	TASK_CHECK(r.ok);
	bool side_face = false;
	for (const EventRecord &e : r.events)
		if (e.face_id <= 1)
			side_face = true;
	TASK_CHECK(side_face);
	TASK_CHECK(r.absorbed_power > 0.8);
	TASK_CHECK(r.detected_power < 0.05);
	TASK_CHECK(near(r.detected_power + r.absorbed_power + r.escaped_power +
	                    r.pending_power,
	                r.launch_power, 1e-8));
	return 0;
}

int run_call_isolation() {
	CrystalScene scene;
	scene.boxes.push_back(
		make_plate(Material::crystal(1.5, 1.7, normalize(Vec(1, 0, 1)))));
	scene.detector = make_detector();
	const TraceConfig cfg = make_config();
	const TraceResult a = trace_scene(scene, make_beam(CVector(1, 1, 0)), cfg);
	const TraceResult b = trace_scene(scene, make_beam(CVector(1, 1, 0)), cfg);
	TASK_CHECK(a.ok && b.ok);
	TASK_CHECK(a.pixels.size() == b.pixels.size());
	for (size_t i = 0; i < a.pixels.size(); ++i)
		TASK_CHECK(a.pixels[i] == b.pixels[i]);
	TASK_CHECK(near(a.detected_power, b.detected_power, 1e-14));
	TASK_CHECK(a.events.size() == b.events.size());
	return 0;
}

int run_ppm_and_linear_array() {
	CrystalScene scene;
	scene.boxes.push_back(
		make_plate(Material::crystal(1.5, 1.7, normalize(Vec(1, 0, 1)))));
	scene.detector = make_detector();
	TraceResult r = trace_scene(scene, make_beam(CVector(1, 1, 0)), make_config());
	TASK_CHECK(r.ok);
	const std::vector<double> linear_before = r.pixels;
	const double exposure = 1.0;
	TASK_CHECK(write_detector_ppm(".task-build/crystal.ppm", r, exposure));
	// PPM exposure mapping never feeds back into the energy ledger.
	for (size_t i = 0; i < r.pixels.size(); ++i)
		TASK_CHECK(r.pixels[i] == linear_before[i]);
	std::ifstream in(".task-build/crystal.ppm");
	std::string magic;
	int w, h, maxv;
	in >> magic >> w >> h >> maxv;
	TASK_CHECK(magic == "P3" && w == r.width && h == r.height && maxv == 255);
	int channels = 0;
	int value;
	std::vector<int> values;
	while (in >> value) {
		TASK_CHECK(value >= 0 && value <= 255);
		values.push_back(value);
		++channels;
	}
	TASK_CHECK(channels == w * h * 3);
	// Grayscale: every triplet has equal channels.
	for (int i = 0; i < w * h; ++i)
		TASK_CHECK(values[3 * i] == values[3 * i + 1] &&
		           values[3 * i + 1] == values[3 * i + 2]);
	// Independently reproduce the gamma-mapped value of the ordinary pixel.
	const double linear = r.pixels[100 * r.width + 100];
	const int expected = int(std::pow(std::min(1.0, exposure * linear), 1.0 / 2.2) *
	                         255.0 + 0.5);
	TASK_CHECK(values[3 * (100 * r.width + 100)] == expected);
	TASK_CHECK(expected > 0);
	return 0;
}

} // namespace

const struct task_case task_cases[] = {
	{"interface", "fresnel_isotropic", run_fresnel_isotropic},
	{"interface", "maxwell_positive_birefringence", run_maxwell_positive},
	{"interface", "negative_birefringence", run_negative_birefringence},
	{"interface", "crystal_side_incidence", run_crystal_side_incidence},
	{"interface", "rotated_optical_axis", run_rotated_axis},
	{"interface", "total_reflection", run_total_reflection},
	{"interface", "tangential_wavevector_matching", run_tangential_matching},
	{"transport", "branch_identities", run_branch_identities},
	{"transport", "side_face_exit", run_side_exit},
	{"transport", "sphere_blocks_branch", run_sphere_blocks},
	{"transport", "event_budget_ledger", run_event_budget},
	{"transport", "storage_budget_ledger", run_storage_budget},
	{"transport", "escaped_branch", run_escape},
	{"transport", "edge_hit_unresolved", run_edge_unresolved},
	{"detector", "double_image_positions", run_double_image},
	{"detector", "polarization_image_power", run_polarization_power},
	{"detector", "whole_scene_rotation", run_whole_scene_rotation},
	{"detector", "two_call_isolation", run_call_isolation},
	{"detector", "ppm_and_linear_ledger", run_ppm_and_linear_array},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
