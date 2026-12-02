#include "optics/bench.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

#include "ppm.h"

namespace edupt {
namespace optics {

namespace {

// ---------------------------------------------------------------------------
// Complex vector algebra
// ---------------------------------------------------------------------------

CVector cvec(const Vec &v) { return CVector(Complex(v.x), Complex(v.y), Complex(v.z)); }

Vec as_real(const CVector &v) { return Vec(v.x.real(), v.y.real(), v.z.real()); }

// ---------------------------------------------------------------------------
// Real material relations
// epsilon = no^2 I + (ne^2-no^2) a a^T
// epsilon^-1 v = v/no^2 + (1/ne^2 - 1/no^2) a (a.v)
// ---------------------------------------------------------------------------

Vec eps_inverse_apply(const Material &m, const Vec &v) {
	const double c0 = 1.0 / (m.no * m.no);
	const double c1 = 1.0 / (m.ne * m.ne) - c0;
	return v * c0 + m.axis * (c1 * dot(m.axis, v));
}

CVector eps_inverse_apply(const Material &m, const CVector &v) {
	const double c0 = 1.0 / (m.no * m.no);
	const double c1 = 1.0 / (m.ne * m.ne) - c0;
	return v * c0 + CVector(m.axis) * (c1 * dot(CVector(m.axis), v));
}

// Mex = (I - a a^T)/ne^2 + a a^T/no^2
Vec mex_apply(const Material &m, const Vec &v) {
	const Vec proj = m.axis * dot(m.axis, v);
	const Vec perp = v - proj;
	return perp * (1.0 / (m.ne * m.ne)) + proj * (1.0 / (m.no * m.no));
}

// ---------------------------------------------------------------------------
// Mode roots at a planar interface. The wave vector is k = kt + q*n, where kt
// is the conserved tangential component and n points from A to B.
// ---------------------------------------------------------------------------

struct WaveMode {
	bool propagating;
	int kind;               // ModeKind
	CVector wave;           // full (possibly complex) wave vector
	CVector field;          // unit electric-field basis vector
};

CVector unit_complex(const CVector &v) {
	const double l = std::sqrt(norm(v));
	return v * (1.0 / (l == 0.0 ? 1.0 : l));
}

// Electric eigenfield for a real propagating wave vector.
bool real_eigenfield(const Material &m, const Vec &k, int kind, CVector *out) {
	if (m.isotropic()) {
		Vec ref = std::fabs(k.x) < 0.9 ? Vec(1, 0, 0) : Vec(0, 1, 0);
		Vec e = ref - k * (dot(ref, k) / dot(k, k));
		e = normalize(e);
		*out = CVector(e);
		return true;
	}
	Vec d;
	if (kind == MODE_ORDINARY) {
		d = cross(m.axis, k);       // D || a x k, automatically D.k = 0
		if (d.length_squared() < 1e-18)
			return false;           // optical-axis degeneracy
		d = normalize(d);
	} else {
		// D lies in span(a, k) and obeys D.k = 0.
		d = m.axis - k * (dot(m.axis, k) / dot(k, k));
		if (d.length_squared() < 1e-18)
			return false;
		d = normalize(d);
	}
	const Vec e = normalize(eps_inverse_apply(m, d));
	*out = CVector(e);
	return true;
}

// Electric eigenfield for a complex (evanescent) wave vector.
CVector complex_eigenfield(const Material &m, const CVector &k, int kind) {
	if (m.isotropic()) {
		Vec ref = std::fabs(k.x.real()) < 0.9 ? Vec(1, 0, 0) : Vec(0, 1, 0);
		CVector e = CVector(ref) - k * (dot(CVector(ref), k) / dot(k, k));
		return unit_complex(e);
	}
	CVector d;
	if (kind == MODE_ORDINARY) {
		d = cross(CVector(m.axis), k);
	} else {
		d = CVector(m.axis) - k * (dot(CVector(m.axis), k) / dot(k, k));
	}
	return unit_complex(eps_inverse_apply(m, d));
}

double real_dispersion_residual(const Material &m, const Vec &k) {
	if (m.isotropic())
		return std::fabs(dot(k, k) - m.no * m.no);
	const Vec mex_k = mex_apply(m, k);
	const double ord = std::fabs(dot(k, k) - m.no * m.no);
	const double ex = std::fabs(dot(k, mex_k) - 1.0);
	return std::min(ord, ex);
}

// Build the two modes of `m` selected for one interface side.
// side 0: reflected (propagating S.n < 0, evanescent Im(q) < 0)
// side 1: transmitted (propagating S.n > 0, evanescent Im(q) > 0)
bool build_side_modes(const Material &m, const Vec &kt, const Vec &n, int side,
                      std::vector<WaveMode> *modes, std::string *err) {
	const double want_sign = side == 0 ? -1.0 : 1.0;
	auto select_real = [&](double q_plus, double q_minus, int kind) -> bool {
		double chosen = std::numeric_limits<double>::quiet_NaN();
		for (double q : {q_plus, q_minus}) {
			const Vec k = kt + n * q;
			CVector e;
			if (!real_eigenfield(m, k, kind, &e)) {
				*err = "optical-axis degeneracy in mode construction";
				return false;
			}
			const Vec s = poynting(k, e);
			if (s.length_squared() < 1e-24) {
				*err = "vanishing energy flow in mode construction";
				return false;
			}
			if (dot(normalize(s), n) * want_sign > 0.0) {
				chosen = q;
				break;
			}
		}
		if (!std::isfinite(chosen)) {
			*err = "no propagating root with the required energy-flow sign";
			return false;
		}
		const Vec k = kt + n * chosen;
		if (real_dispersion_residual(m, k) > 1e-9) {
			*err = "dispersion root out of tolerance";
			return false;
		}
		CVector e;
		if (!real_eigenfield(m, k, kind, &e)) {
			*err = "mode construction failed after root selection";
			return false;
		}
		modes->push_back(WaveMode{true, kind, cvec(k), e});
		return true;
	};
	auto select_evanescent = [&](Complex q_plus, Complex q_minus, int kind) {
		Complex q = q_plus;
		if (side == 1 ? q.imag() <= 0.0 : q.imag() >= 0.0)
			q = q_minus;
		const CVector k = cvec(kt) + CVector(n) * q;
		const CVector e = complex_eigenfield(m, k, kind);
		modes->push_back(WaveMode{false, kind, k, e});
	};

	if (m.isotropic()) {
		const double rad = m.no * m.no - dot(kt, kt);
		if (rad >= 0.0) {
			if (rad < 1e-12) {
				*err = "root at the critical angle is numerically unresolved";
				return false;
			}
			const double q = std::sqrt(rad);
			if (!select_real(q, -q, MODE_ISOTROPIC))
				return false;
			// Two independent transverse polarizations share the same wave vector.
			WaveMode first = modes->back();
			const Vec k = as_real(first.wave);
			Vec ref = std::fabs(k.x) < 0.9 ? Vec(1, 0, 0) : Vec(0, 1, 0);
			Vec e1 = ref - k * (dot(ref, k) / dot(k, k));
			e1 = normalize(e1);
			Vec e2 = normalize(cross(k, e1));
			modes->back().field = CVector(e1);
			modes->push_back(WaveMode{true, MODE_ISOTROPIC, cvec(k), CVector(e2)});
		} else {
			if (std::fabs(rad) < 1e-12) {
				*err = "root at the critical angle is numerically unresolved";
				return false;
			}
			const double kap = std::sqrt(-rad);
			select_evanescent(Complex(0.0, kap), Complex(0.0, -kap), MODE_ISOTROPIC);
			const CVector k = modes->back().wave;
			CVector ref = std::fabs(k.x.real()) < 0.9 ? CVector(1, 0, 0) : CVector(0, 1, 0);
			CVector e1 = unit_complex(ref - k * (dot(ref, k) / dot(k, k)));
			CVector e2 = unit_complex(cross(k, e1));
			modes->back().field = e1;
			modes->push_back(WaveMode{false, MODE_ISOTROPIC, k, e2});
		}
		return true;
	}

	// Ordinary family: q^2 = no^2 - |kt|^2.
	const double rad_o = m.no * m.no - dot(kt, kt);
	if (rad_o >= 0.0) {
		if (rad_o < 1e-12) {
			*err = "ordinary root at the critical angle is numerically unresolved";
			return false;
		}
		const double q = std::sqrt(rad_o);
		if (!select_real(q, -q, MODE_ORDINARY))
			return false;
	} else {
		if (std::fabs(rad_o) < 1e-12) {
			*err = "ordinary root at the critical angle is numerically unresolved";
			return false;
		}
		const double kap = std::sqrt(-rad_o);
		select_evanescent(Complex(0.0, kap), Complex(0.0, -kap), MODE_ORDINARY);
	}

	// Extraordinary family: A q^2 + 2B q + (C - 1) = 0.
	const Vec mex_n = mex_apply(m, n);
	const Vec mex_kt = mex_apply(m, kt);
	const double A = dot(n, mex_n);
	const double B = dot(kt, mex_n);
	const double C = dot(kt, mex_kt);
	const double disc = B * B - A * (C - 1.0);
	const double scale = std::max(1.0, B * B + std::fabs(A * (C - 1.0)));
	if (std::fabs(disc) < 1e-12 * scale) {
		*err = "extraordinary root at the critical angle is numerically unresolved";
		return false;
	}
	if (disc > 0.0) {
		const double s = std::sqrt(disc);
		if (!select_real((-B + s) / A, (-B - s) / A, MODE_EXTRAORDINARY))
			return false;
	} else {
		const Complex qp(-B / A, std::sqrt(-disc) / A);
		const Complex qm(-B / A, -std::sqrt(-disc) / A);
		select_evanescent(qp, qm, MODE_EXTRAORDINARY);
	}
	return true;
}

// ---------------------------------------------------------------------------
// 4x4 complex Gaussian elimination with partial pivoting
// ---------------------------------------------------------------------------

bool solve_complex_4x4(Complex mat[4][4], const Complex rhs[4], Complex x[4]) {
	Complex a[4][5];
	for (int i = 0; i < 4; ++i) {
		for (int j = 0; j < 4; ++j)
			a[i][j] = mat[i][j];
		a[i][4] = rhs[i];
	}
	for (int col = 0; col < 4; ++col) {
		int pivot = col;
		double best = std::abs(a[col][col]);
		for (int r = col + 1; r < 4; ++r) {
			if (std::abs(a[r][col]) > best) {
				best = std::abs(a[r][col]);
				pivot = r;
			}
		}
		if (best < 1e-14)
			return false;
		if (pivot != col) {
			for (int j = 0; j <= 4; ++j)
				std::swap(a[col][j], a[pivot][j]);
		}
		for (int r = 0; r < 4; ++r) {
			if (r == col)
				continue;
			const Complex f = a[r][col] / a[col][col];
			for (int j = col; j <= 4; ++j)
				a[r][j] -= f * a[col][j];
		}
	}
	for (int i = 0; i < 4; ++i)
		x[i] = a[i][4] / a[i][i];
	return true;
}

} // namespace

// ---------------------------------------------------------------------------
// CVector operators
// ---------------------------------------------------------------------------

CVector operator+(const CVector &a, const CVector &b) {
	return CVector(a.x + b.x, a.y + b.y, a.z + b.z);
}
CVector operator-(const CVector &a, const CVector &b) {
	return CVector(a.x - b.x, a.y - b.y, a.z - b.z);
}
CVector operator*(const CVector &a, const Complex &s) {
	return CVector(a.x * s, a.y * s, a.z * s);
}
CVector operator*(const Complex &s, const CVector &a) {
	return a * s;
}
CVector operator*(const CVector &a, double s) {
	return a * Complex(s);
}
Complex dot(const CVector &a, const CVector &b) {
	return a.x * b.x + a.y * b.y + a.z * b.z;
}
CVector cross(const CVector &a, const CVector &b) {
	return CVector(a.y * b.z - a.z * b.y,
	               a.z * b.x - a.x * b.z,
	               a.x * b.y - a.y * b.x);
}
CVector conjugate(const CVector &a) {
	return CVector(std::conj(a.x), std::conj(a.y), std::conj(a.z));
}
double norm(const CVector &a) {
	return std::norm(a.x) + std::norm(a.y) + std::norm(a.z);
}
CVector normalized(const CVector &a) {
	return unit_complex(a);
}
Vec poynting(const Vec &k, const CVector &e) {
	const CVector h = cross(CVector(k), e);
	const CVector s = cross(e, conjugate(h)) * 0.5;
	return Vec(s.x.real(), s.y.real(), s.z.real());
}
Vec poynting(const CVector &k, const CVector &e) {
	const CVector h = cross(k, e);
	const CVector s = cross(e, conjugate(h)) * 0.5;
	return Vec(s.x.real(), s.y.real(), s.z.real());
}

// ---------------------------------------------------------------------------
// Interface solving
// ---------------------------------------------------------------------------

InterfaceSolution solve_interface(const Material &a, const Material &b,
                                  const Vec &normal, const PlaneWave &incident) {
	InterfaceSolution sol;
	const Vec n = normalize(normal);

	const Vec s_inc = poynting(incident.wave, incident.field);
	const double f_inc = dot(s_inc, n);
	// Relative test: a repeatedly reflected weak branch legitimately has a
	// small absolute flux but its energy flow must still point at the face.
	if (!(f_inc > 1e-12 * s_inc.length())) {
		sol.ok = false;
		sol.diagnostic = "incident wave does not carry energy toward the interface";
		return sol;
	}
	if (a.isotropic() &&
	    std::abs(dot(incident.wave, incident.field)) >
	        1e-9 * incident.wave.length() * std::sqrt(norm(incident.field))) {
		sol.ok = false;
		sol.diagnostic = "incident electric field is not transverse to its wave vector";
		return sol;
	}
	if (incident.mode == MODE_ORDINARY || incident.mode == MODE_EXTRAORDINARY) {
		if (real_dispersion_residual(a, incident.wave) > 1e-9) {
			sol.ok = false;
			sol.diagnostic = "incident wave violates its dispersion relation";
			return sol;
		}
	}

	// Tangential basis of the interface plane.
	Vec ref = std::fabs(n.x) < 0.9 ? Vec(1, 0, 0) : Vec(0, 1, 0);
	const Vec t1 = normalize(cross(n, ref));
	const Vec t2 = cross(n, t1);

	const Vec kt = n * dot(incident.wave, n) * (-1.0) + incident.wave; // kt = k - n(k.n)

	std::vector<WaveMode> side_a, side_b;
	if (!build_side_modes(a, kt, n, 0, &side_a, &sol.diagnostic) ||
	    !build_side_modes(b, kt, n, 1, &side_b, &sol.diagnostic)) {
		sol.ok = false;
		return sol;
	}
	if (side_a.size() != 2 || side_b.size() != 2) {
		sol.ok = false;
		sol.diagnostic = "interface must present two modes on each side";
		return sol;
	}

	struct Column {
		WaveMode mode;
		int side;
	};
	std::vector<Column> columns;
	for (const WaveMode &m : side_a)
		columns.push_back(Column{m, 0});
	for (const WaveMode &m : side_b)
		columns.push_back(Column{m, 1});

	// Four tangential E/H continuity equations.
	Complex mat[4][4], rhs[4];
	for (int j = 0; j < 4; ++j) {
		const CVector h = cross(columns[j].mode.wave, columns[j].mode.field);
		mat[0][j] = dot(CVector(t1), columns[j].mode.field);
		mat[1][j] = dot(CVector(t2), columns[j].mode.field);
		mat[2][j] = dot(CVector(t1), h);
		mat[3][j] = dot(CVector(t2), h);
	}
	const CVector h_inc = cross(CVector(incident.wave), incident.field);
	rhs[0] = -dot(CVector(t1), incident.field);
	rhs[1] = -dot(CVector(t2), incident.field);
	rhs[2] = -dot(CVector(t1), h_inc);
	rhs[3] = -dot(CVector(t2), h_inc);

	Complex amp[4];
	if (!solve_complex_4x4(mat, rhs, amp)) {
		sol.ok = false;
		sol.diagnostic = "singular tangential Maxwell system";
		return sol;
	}

	// Boundary residual relative to the incident tangential field scale.
	CVector res_e = incident.field;
	CVector res_h = h_inc;
	double rhs_scale = 0.0;
	for (int r = 0; r < 4; ++r)
		rhs_scale += std::norm(rhs[r]);
	rhs_scale = std::sqrt(rhs_scale);
	for (int j = 0; j < 4; ++j) {
		res_e = res_e + columns[j].mode.field * amp[j];
		res_h = res_h + cross(columns[j].mode.wave, columns[j].mode.field) * amp[j];
	}
	const double res_norm = std::sqrt(
		std::norm(dot(CVector(t1), res_e)) + std::norm(dot(CVector(t2), res_e)) +
		std::norm(dot(CVector(t1), res_h)) + std::norm(dot(CVector(t2), res_h)));
	sol.residual = rhs_scale > 0.0 ? res_norm / rhs_scale : res_norm;
	if (sol.residual > 1e-9) {
		sol.ok = false;
		sol.diagnostic = "tangential Maxwell boundary residual too large";
		return sol;
	}

	for (int side = 0; side < 2; ++side) {
		if (side == 0 ? a.isotropic() : b.isotropic()) {
			// Combine the two collinear isotropic polarizations coherently.
			CVector e_comb;
			CVector k_comb;
			bool any = false;
			bool any_prop = false;
			for (int j = 0; j < 4; ++j) {
				if (columns[j].side != side)
					continue;
				any = true;
				e_comb = e_comb + columns[j].mode.field * amp[j];
				k_comb = columns[j].mode.wave;
				if (columns[j].mode.propagating)
					any_prop = true;
			}
			if (!any)
				continue;
			InterfaceOutgoing out;
			out.propagating = any_prop;
			out.side = side;
			out.mode = MODE_ISOTROPIC;
			out.wave_vector = as_real(k_comb);
			out.wave_complex = k_comb;
			out.field = e_comb;
			out.power_ratio = 0.0;
			if (any_prop) {
				const Vec f = poynting(out.wave_vector, e_comb);
				const double flux = dot(f, n);
				double ratio = side == 0 ? -flux / f_inc : flux / f_inc;
				if (std::fabs(ratio) < 1e-13)
					ratio = 0.0;
				out.power_ratio = ratio;
				if (ratio > 0.0) {
					if (side == 0)
						sol.reflectance += ratio;
					else
						sol.transmittance += ratio;
				}
			}
			// Evanescent isotropic waves (e.g. total internal reflection) match
			// the boundary fields but carry no outgoing ray power.
			sol.outgoing.push_back(out);
			continue;
		}

		for (int j = 0; j < 4; ++j) {
			if (columns[j].side != side)
				continue;
			const WaveMode &wm = columns[j].mode;
			InterfaceOutgoing out;
			out.propagating = wm.propagating;
			out.side = side;
			out.mode = wm.kind;
			out.wave_vector = as_real(wm.wave);
			out.wave_complex = wm.wave;
			out.field = wm.field * amp[j];
			out.power_ratio = 0.0;
			if (wm.propagating) {
				const Vec f = poynting(out.wave_vector, out.field);
				const double flux = dot(f, n);
				double ratio = side == 0 ? -flux / f_inc : flux / f_inc;
				if (std::fabs(ratio) < 1e-13)
					ratio = 0.0;
				out.power_ratio = ratio;
				if (ratio > 0.0) {
					if (side == 0)
						sol.reflectance += ratio;
					else
						sol.transmittance += ratio;
				}
			}
			sol.outgoing.push_back(out);
		}
	}

	if (std::fabs(sol.reflectance + sol.transmittance - 1.0) > 1e-8) {
		sol.ok = false;
		sol.diagnostic = "normal energy flux is not conserved";
		return sol;
	}
	return sol;
}

// ---------------------------------------------------------------------------
// Box geometry
// ---------------------------------------------------------------------------

namespace {

struct BoxHit {
	bool hit;
	bool edge;          // too close to an edge/corner for a supported face hit
	double distance;
	int face_id;        // 2*axis + (high ? 1 : 0)
	Vec point;
	Vec outward_normal;
};

Vec box_local(const CrystalBox &box, const Vec &p) {
	return Vec(dot(box.axis[0], p - box.origin),
	           dot(box.axis[1], p - box.origin),
	           dot(box.axis[2], p - box.origin));
}

bool box_contains(const CrystalBox &box, const Vec &p) {
	const Vec l = box_local(box, p);
	return std::fabs(l.x) <= box.half_extent.x + 1e-10 &&
	       std::fabs(l.y) <= box.half_extent.y + 1e-10 &&
	       std::fabs(l.z) <= box.half_extent.z + 1e-10;
}

BoxHit box_intersect(const CrystalBox &box, const Vec &org, const Vec &dir) {
	BoxHit result{false, false, 0.0, -1, Vec(), Vec()};
	const Vec l0 = box_local(box, org);
	const Vec ld(dot(box.axis[0], dir), dot(box.axis[1], dir), dot(box.axis[2], dir));
	double t_near = -std::numeric_limits<double>::infinity();
	double t_far = std::numeric_limits<double>::infinity();
	int near_axis = -1, far_axis = -1;
	double near_sign = 0.0, far_sign = 0.0;
	for (int i = 0; i < 3; ++i) {
		const double h = (&box.half_extent.x)[i];
		const double o = (&l0.x)[i];
		const double d = (&ld.x)[i];
		if (std::fabs(d) < 1e-15) {
			if (o < -h || o > h)
				return result;
			continue;
		}
		double t_lo = (-h - o) / d;   // low face, outward normal -axis[i]
		double t_hi = (h - o) / d;    // high face, outward normal +axis[i]
		double lo_sign = -1.0, hi_sign = 1.0;
		if (t_lo > t_hi) {
			std::swap(t_lo, t_hi);
			std::swap(lo_sign, hi_sign);
		}
		if (t_lo > t_near) {
			t_near = t_lo;
			near_axis = i;
			near_sign = lo_sign;
		}
		if (t_hi < t_far) {
			t_far = t_hi;
			far_axis = i;
			far_sign = hi_sign;
		}
	}
	if (t_far < t_near || t_far <= 1e-11)
		return result;
	// A ray starting inside the box leaves through the far face; a ray in air
	// enters through the near face.
	const bool inside = t_near <= 1e-11;
	double t;
	int hit_axis;
	double hit_sign;
	if (inside) {
		t = t_far;
		hit_axis = far_axis;
		hit_sign = far_sign;
	} else {
		t = t_near;
		hit_axis = near_axis;
		hit_sign = near_sign;
		if (t <= 1e-11)
			return result;
	}
	const Vec p = org + dir * t;
	const Vec l = box_local(box, p);
	// Interior-of-face requirement: keep 1e-6 away from every other edge.
	for (int j = 0; j < 3; ++j) {
		if (j == hit_axis)
			continue;
		const double h = (&box.half_extent.x)[j];
		if (std::fabs((&l.x)[j]) > h - 1e-6) {
			result.hit = true;
			result.edge = true;
			result.distance = t;
			result.point = p;
			return result;
		}
	}
	result.hit = true;
	result.distance = t;
	result.face_id = 2 * hit_axis + (hit_sign > 0.0 ? 1 : 0);
	result.point = p;
	result.outward_normal = box.axis[hit_axis] * hit_sign;
	return result;
}

// Separating-axis test for two oriented boxes.
bool boxes_overlap(const CrystalBox &a, const CrystalBox &b) {
	const Vec ax[3] = {a.axis[0], a.axis[1], a.axis[2]};
	const Vec bx[3] = {b.axis[0], b.axis[1], b.axis[2]};
	const Vec delta = b.origin - a.origin;
	Vec axes[15];
	for (int i = 0; i < 3; ++i)
		axes[i] = ax[i];
	for (int i = 0; i < 3; ++i)
		axes[3 + i] = bx[i];
	int idx = 6;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			axes[idx++] = normalize(cross(ax[i], bx[j]));
	for (int k = 0; k < 15; ++k) {
		const Vec &l = axes[k];
		double ra = 0.0, rb = 0.0;
		for (int i = 0; i < 3; ++i) {
			ra += std::fabs(dot(ax[i], l)) * (&a.half_extent.x)[i];
			rb += std::fabs(dot(bx[i], l)) * (&b.half_extent.x)[i];
		}
		if (std::fabs(dot(delta, l)) > ra + rb + 1e-9)
			return false;
	}
	return true;
}

bool sphere_hits_box(const CrystalBox &box, const BlackSphere &s) {
	const Vec l = box_local(box, s.position);
	const Vec clamped(std::max(-box.half_extent.x, std::min(box.half_extent.x, l.x)),
	                  std::max(-box.half_extent.y, std::min(box.half_extent.y, l.y)),
	                  std::max(-box.half_extent.z, std::min(box.half_extent.z, l.z)));
	const Vec closest = box.origin + box.axis[0] * clamped.x +
	                    box.axis[1] * clamped.y + box.axis[2] * clamped.z;
	return (closest - s.position).length_squared() <= s.radius * s.radius + 1e-9;
}

struct SceneHit {
	enum Kind { NONE, BOX, SPHERE, DETECTOR };
	Kind kind = NONE;
	double distance = std::numeric_limits<double>::infinity();
	int box_id = -1;
	int face_id = -1;
	bool edge = false;
	Vec point;
	Vec outward_normal;
};

SceneHit cast_branch(const CrystalScene &scene, const Vec &org, const Vec &dir,
                     int skip_face_key) {
	SceneHit best;
	for (int i = 0; i < (int)scene.boxes.size(); ++i) {
		const BoxHit bh = box_intersect(scene.boxes[i], org, dir);
		if (!bh.hit)
			continue;
		const int key = 6 * i + bh.face_id;
		if (key == skip_face_key && bh.distance < 1e-8)
			continue;
		if (bh.distance < best.distance) {
			best.kind = SceneHit::BOX;
			best.distance = bh.distance;
			best.box_id = i;
			best.face_id = bh.face_id;
			best.edge = bh.edge;
			best.point = bh.point;
			best.outward_normal = bh.outward_normal;
		}
	}
	for (int i = 0; i < (int)scene.spheres.size(); ++i) {
		// Black occluders keep using the existing Sphere::intersect.
		Sphere sphere(scene.spheres[i].radius, scene.spheres[i].position,
		              Color(), Color(), REFLECTION_TYPE_DIFFUSE);
		Hitpoint hp;
		if (sphere.intersect(Ray(org, dir), &hp) && hp.distance < best.distance) {
			best.kind = SceneHit::SPHERE;
			best.distance = hp.distance;
			best.point = hp.position;
		}
	}
	{
		const Detector &det = scene.detector;
		const Vec plane_n = normalize(cross(det.u_dir, det.v_dir));
		const double denom = dot(dir, plane_n);
		if (std::fabs(denom) > 1e-12) {
			const double t = dot(det.origin - org, plane_n) / denom;
			if (t > 1e-10 && t < best.distance) {
				const Vec p = org + dir * t;
				const double lu = dot(p - det.origin, det.u_dir);
				const double lv = dot(p - det.origin, det.v_dir);
				if (lu >= 0.0 && lv >= 0.0 &&
				    lu < det.width * det.pixel_width &&
				    lv < det.height * det.pixel_height) {
					best.kind = SceneHit::DETECTOR;
					best.distance = t;
					best.point = p;
				}
			}
		}
	}
	return best;
}

struct Branch {
	long long history_id;
	Vec position;
	Vec wave;
	CVector field;
	double power;
	int medium;     // box index, or -1 for air
	int mode;       // eigenmode in the current medium (isotropic once back in air)
	int lineage;    // most recent crystal eigenmode, for detector image identity
	int events;
	int last_face_key;
};

} // namespace

// ---------------------------------------------------------------------------
// Validation
// ---------------------------------------------------------------------------

bool validate_scene(const CrystalScene &scene, const Beam &beam,
                    const TraceConfig &config, std::string *error) {
	auto fail = [&](const std::string &msg) {
		if (error)
			*error = msg;
		return false;
	};
	auto bounded = [&](const Vec &v) {
		return std::fabs(v.x) <= 100.0 + 1e-9 &&
		       std::fabs(v.y) <= 100.0 + 1e-9 &&
		       std::fabs(v.z) <= 100.0 + 1e-9;
	};
	if (scene.boxes.empty() || scene.boxes.size() > 4)
		return fail("scene must contain 1..4 crystal boxes");
	if (scene.spheres.size() > 16)
		return fail("at most 16 black spheres are allowed");
	for (int i = 0; i < (int)scene.boxes.size(); ++i) {
		const CrystalBox &b = scene.boxes[i];
		if (!bounded(b.origin) || !bounded(b.half_extent))
			return fail("box coordinates exceed the supported magnitude");
		if (b.half_extent.x < 1e-3 || b.half_extent.y < 1e-3 || b.half_extent.z < 1e-3)
			return fail("box half extents must be at least 1e-3");
		for (int j = 0; j < 3; ++j) {
			if (std::fabs(b.axis[j].length() - 1.0) > 1e-10)
				return fail("box frame axis is not unit");
		}
		for (int j = 0; j < 3; ++j)
			for (int k = j + 1; k < 3; ++k)
				if (std::fabs(dot(b.axis[j], b.axis[k])) > 1e-10)
					return fail("box frame is not orthogonal");
		if ((cross(b.axis[0], b.axis[1]) - b.axis[2]).length() > 1e-10)
			return fail("box frame is not right handed");
		const Material &m = b.material;
		if (m.no < 1.0 || m.no > 2.5 || m.ne < 1.0 || m.ne > 2.5)
			return fail("indices must lie in [1, 2.5]");
		if (!(m.no == m.ne || std::fabs(m.no - m.ne) >= 1e-3))
			return fail("indices must be equal or differ by at least 1e-3");
		if (!m.isotropic() && std::fabs(m.axis.length() - 1.0) > 1e-10)
			return fail("optical axis director must be unit");
	}
	for (int i = 0; i < (int)scene.boxes.size(); ++i)
		for (int j = i + 1; j < (int)scene.boxes.size(); ++j)
			if (boxes_overlap(scene.boxes[i], scene.boxes[j]))
				return fail("boxes must be disjoint and non-touching");
	for (int i = 0; i < (int)scene.boxes.size(); ++i)
		for (const BlackSphere &s : scene.spheres) {
			if (!bounded(s.position) || s.radius <= 0.0 || s.radius > 100.0)
				return fail("sphere radius/position out of range");
			if (sphere_hits_box(scene.boxes[i], s))
				return fail("spheres must be disjoint from boxes");
		}
	const Detector &d = scene.detector;
	if (d.width <= 0 || d.height <= 0 || d.pixel_width <= 0.0 || d.pixel_height <= 0.0)
		return fail("detector dimensions and pixel sizes must be positive");
	if (std::fabs(d.u_dir.length() - 1.0) > 1e-10 ||
	    std::fabs(d.v_dir.length() - 1.0) > 1e-10 ||
	    std::fabs(dot(d.u_dir, d.v_dir)) > 1e-10)
		return fail("detector axes must be orthonormal");
	if (!bounded(d.origin))
		return fail("detector origin out of range");
	const Vec corners[4] = {
		d.origin,
		d.origin + d.u_dir * (d.width * d.pixel_width),
		d.origin + d.v_dir * (d.height * d.pixel_height),
		d.origin + d.u_dir * (d.width * d.pixel_width) +
			d.v_dir * (d.height * d.pixel_height)
	};
	for (const Vec &c : corners) {
		if (!bounded(c))
			return fail("detector rectangle exceeds the supported magnitude");
		for (const CrystalBox &b : scene.boxes)
			if (box_contains(b, c))
				return fail("detector must lie in air");
	}
	if (std::fabs(beam.wave_vector.length() - 1.0) > 1e-10)
		return fail("beam wave vector must be a unit air direction");
	if (norm(beam.electric_field) <= 0.0)
		return fail("beam electric field must be nonzero");
	if (std::abs(dot(beam.electric_field, CVector(beam.wave_vector))) >
	    1e-8 * std::sqrt(norm(beam.electric_field)))
		return fail("beam electric field must be transverse to its wave vector");
	if (!(beam.power > 0.0))
		return fail("beam power must be positive");
	if (!bounded(beam.position))
		return fail("beam position out of range");
	for (const CrystalBox &b : scene.boxes)
		if (box_contains(b, beam.position))
			return fail("beam must start in air");
	for (const BlackSphere &s : scene.spheres)
		if ((beam.position - s.position).length() <= s.radius)
			return fail("beam must start outside the black spheres");
	if (config.max_events < 1 || config.max_events > 32)
		return fail("max_events must lie in 1..32");
	if (config.max_live_branches < 1 || config.max_live_branches > 100000)
		return fail("max_live_branches must lie in 1..100000");
	if (!(config.min_power > 0.0) ||
	    config.min_power < 1e-12 * beam.power - 1e-300)
		return fail("min_power must be positive and at least 1e-12 of launch power");
	return true;
}

// ---------------------------------------------------------------------------
// Deterministic whole-scene beam tracing
// ---------------------------------------------------------------------------

TraceResult trace_scene(const CrystalScene &scene, const Beam &beam,
                        const TraceConfig &config) {
	TraceResult result;
	result.width = scene.detector.width;
	result.height = scene.detector.height;
	result.pixels.assign(result.width * result.height, 0.0);
	result.launch_power = beam.power;

	std::string error;
	if (!validate_scene(scene, beam, config, &error)) {
		result.ok = false;
		result.diagnostic = error;
		return result;
	}

	std::vector<Branch> live;
	live.reserve(std::min(config.max_live_branches, 4096));
	long long next_history = 1;
	live.push_back(Branch{0, beam.position, beam.wave_vector, beam.electric_field,
	                      beam.power, -1, MODE_ISOTROPIC, MODE_ISOTROPIC, 0, -1});

	auto park_pending = [&](const Branch &br) {
		result.pending_power += br.power;
	};

	while (!live.empty()) {
		const Branch br = live.back();
		live.pop_back();

		// The contract parks any branch below the power floor instead of
		// letting it reach a detector, a sphere or an escape boundary.
		if (br.power < config.min_power) {
			result.pending_power += br.power;
			continue;
		}

		const Vec s = poynting(br.wave, br.field);
		if (s.length_squared() <= 1e-28) {
			result.ok = false;
			result.diagnostic = "branch carries no energy flow";
			park_pending(br);
			continue;
		}
		const Vec dir = normalize(s);
		const SceneHit hit = cast_branch(scene, br.position, dir, br.last_face_key);

		if (hit.kind == SceneHit::NONE) {
			result.escaped_power += br.power;
			continue;
		}
		if (hit.kind == SceneHit::SPHERE) {
			result.absorbed_power += br.power;
			continue;
		}
		if (hit.kind == SceneHit::DETECTOR) {
			const Detector &det = scene.detector;
			const double lu = dot(hit.point - det.origin, det.u_dir);
			const double lv = dot(hit.point - det.origin, det.v_dir);
			const int pu = (int)std::floor(lu / det.pixel_width);
			const int pv = (int)std::floor(lv / det.pixel_height);
			if (pu >= 0 && pu < det.width && pv >= 0 && pv < det.height) {
				result.pixels[pv * det.width + pu] += br.power;
				result.detected_power += br.power;
				result.detector_hits.push_back(
					DetectorHit{br.history_id, br.lineage, hit.point, lu, lv, br.power});
			} else {
				result.escaped_power += br.power;
			}
			continue;
		}

		if (hit.edge) {
			result.ok = false;
			result.diagnostic = "hit within 1e-6 of a box edge is numerically unresolved";
			park_pending(br);
			continue;
		}

		if (br.events >= config.max_events) {
			park_pending(br);
			continue;
		}

		const CrystalBox &box = scene.boxes[hit.box_id];
		const bool from_inside = br.medium == hit.box_id;
		const Material mat_air = Material::air();
		const Material &mat_a = from_inside ? box.material : mat_air;
		const Material &mat_b = from_inside ? mat_air : box.material;
		const Vec n = from_inside ? hit.outward_normal : hit.outward_normal * (-1.0);

		PlaneWave incident;
		incident.position = hit.point;
		incident.wave = br.wave;
		incident.field = br.field;
		incident.mode = br.mode;

		const InterfaceSolution sol = solve_interface(mat_a, mat_b, n, incident);
		if (!sol.ok) {
			result.ok = false;
			if (result.diagnostic.empty())
				result.diagnostic = sol.diagnostic;
			park_pending(br);
			continue;
		}

		for (const InterfaceOutgoing &out : sol.outgoing) {
			if (!out.propagating || out.power_ratio <= 0.0)
				continue;
			const double child_power = br.power * out.power_ratio;
			const long long child_id = next_history++;

			EventRecord ev;
			ev.history_id = child_id;
			ev.box_id = hit.box_id;
			ev.face_id = hit.face_id;
			ev.mode_in = br.mode;
			ev.mode_out = out.mode;
			ev.side = out.side;
			ev.position = hit.point;
			ev.normal = n;
			ev.k_in = br.wave;
			ev.k_out = out.wave_vector;
			ev.e_in = br.field;
			ev.e_out = out.field;
			const Vec s_out = poynting(out.wave_vector, out.field);
			ev.s_direction = normalize(s_out);
			ev.power_in = br.power;
			ev.power_out = child_power;
			ev.residual = sol.residual;
			ev.reflectance = sol.reflectance;
			ev.transmittance = sol.transmittance;
			result.events.push_back(ev);

			if (child_power < config.min_power) {
				result.pending_power += child_power;
				continue;
			}
			if ((int)live.size() >= config.max_live_branches) {
				result.ok = false;
				result.diagnostic = "live branch storage exhausted";
				result.pending_power += child_power;
				continue;
			}
			Branch child;
			child.history_id = child_id;
			child.position = hit.point;
			child.wave = out.wave_vector;
			child.field = out.field;
			child.power = child_power;
			child.medium = out.side == 0 ? br.medium : (from_inside ? -1 : hit.box_id);
			child.mode = out.mode;
			// Inside an anisotropic crystal the lineage is the current
			// ordinary/extraordinary eigenmode. In isotropic glass or back in
			// air the most recent crystal identity is retained, so the two
			// detector images stay distinguishable even after the wave is
			// isotropic again.
			if (child.medium >= 0 &&
			    !scene.boxes[child.medium].material.isotropic())
				child.lineage = out.mode;
			else
				child.lineage = br.lineage;
			child.events = br.events + 1;
			child.last_face_key = 6 * hit.box_id + hit.face_id;
			live.push_back(child);
		}
	}

	const double total = result.detected_power + result.absorbed_power +
	                     result.escaped_power + result.pending_power;
	if (std::fabs(total - result.launch_power) > 1e-8 * result.launch_power) {
		result.ok = false;
		result.diagnostic = "power ledger does not close: sum=" +
		                    std::to_string(total) + " launch=" +
		                    std::to_string(result.launch_power);
	}
	return result;
}

// ---------------------------------------------------------------------------
// PPM output (grayscale, exposure never touches the linear array)
// ---------------------------------------------------------------------------

bool write_detector_ppm(const std::string &path, const TraceResult &result, double exposure) {
	if (exposure <= 0.0 || result.width <= 0 || result.height <= 0)
		return false;
	FILE *f = std::fopen(path.c_str(), "wb");
	if (!f)
		return false;
	std::fprintf(f, "P3\n%d %d\n%d\n", result.width, result.height, 255);
	for (int i = 0; i < result.width * result.height; ++i) {
		// Exposure/gamma mapping happens only at export; the linear array and
		// the power ledger are never modified by this conversion.
		const double mapped = std::min(1.0, exposure * result.pixels[i]);
		const int v = to_int(mapped);
		std::fprintf(f, "%d %d %d ", v, v, v);
	}
	std::fclose(f);
	return true;
}

} // namespace optics
} // namespace edupt
