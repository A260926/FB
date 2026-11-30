#include "ofbx_morph.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <vector>

namespace ofbx {
namespace {

constexpr double kTimeMin = 0.0;
constexpr double kTimeMax = 1000.0;
constexpr double kKeySpacing = 1e-4;
constexpr double kValueLimit = 1e3;
constexpr double kCoordLimit = 100.0;
constexpr double kEventMerge = 1e-9;

void invalid(const char* msg)
{
	throw std::invalid_argument(msg);
}

bool finite(double v) { return std::isfinite(v); }

double toDouble(const Vec3& v, int axis)
{
	// Vec3 is either FVec3 or DVec3 depending on OFBX_DOUBLE_PRECISION.
	return axis == 0 ? (double)v.x : (axis == 1 ? (double)v.y : (double)v.z);
}

struct ShapeDef
{
	std::size_t target_index = 0;
	double lo = 0;      // lower threshold of the band where this target rises
	double hi = 0;      // threshold of this target
	double next = 0;    // next threshold (unused when last)
	bool last = false;
};

struct ChannelEval
{
	const std::vector<MorphKey>* keys = nullptr; // null when there is no track
	double constant = 0;                          // DeformPercent when keys == nullptr
	std::vector<ShapeDef> shapes;

	double value(double t) const
	{
		if (!keys) return constant;
		const std::vector<MorphKey>& k = *keys;
		if (k.size() == 1) return k[0].percent;
		if (t <= k.front().time) return k.front().percent;
		if (t >= k.back().time) return k.back().percent;
		std::size_t j = 0;
		while (j + 2 < k.size() && k[j + 1].time <= t) ++j;
		const double dt = k[j + 1].time - k[j].time;
		const double s = (t - k[j].time) / dt;
		const double s2 = s * s;
		const double s3 = s2 * s;
		const double h00 = 2 * s3 - 3 * s2 + 1;
		const double h10 = s3 - 2 * s2 + s;
		const double h01 = -2 * s3 + 3 * s2;
		const double h11 = s3 - s2;
		return h00 * k[j].percent + h10 * dt * k[j].out_slope +
		       h01 * k[j + 1].percent + h11 * dt * k[j + 1].in_slope;
	}

	// One sided derivative with respect to seconds.
	double derivative(double t, int side) const
	{
		if (!keys) return 0;
		const std::vector<MorphKey>& k = *keys;
		if (k.size() == 1) return 0;
		if (t < k.front().time || t > k.back().time) return 0;
		if (t == k.front().time) return side > 0 ? k.front().out_slope : 0;
		if (t == k.back().time) return side < 0 ? k.back().in_slope : 0;

		std::size_t j = 0;
		while (j + 2 < k.size() && k[j + 1].time <= t) ++j;

		if (t == k[j].time) return side < 0 ? k[j].in_slope : k[j].out_slope;
		if (t == k[j + 1].time) return side < 0 ? k[j + 1].in_slope : k[j + 1].out_slope;

		const double dt = k[j + 1].time - k[j].time;
		const double s = (t - k[j].time) / dt;
		const double a3 = 2 * k[j].percent + dt * k[j].out_slope -
		                  2 * k[j + 1].percent + dt * k[j + 1].in_slope;
		const double a2 = -3 * k[j].percent - 2 * dt * k[j].out_slope +
		                  3 * k[j + 1].percent - dt * k[j + 1].in_slope;
		const double a1 = dt * k[j].out_slope;
		const double dhds = 3 * a3 * s * s + 2 * a2 * s + a1;
		return dhds / dt;
	}
};

double weightValue(const ShapeDef& shape, double p)
{
	if (p <= shape.lo) return 0;
	if (p <= shape.hi) return (p - shape.lo) / (shape.hi - shape.lo);
	if (shape.last) return 1;
	if (p < shape.next) return (shape.next - p) / (shape.next - shape.hi);
	return 0;
}

// Slope of a target's weight with respect to percent, for a percent value that
// lies strictly inside one band (or on a plateau). Controlled pieces.
double weightSlope(const ShapeDef& shape, double p)
{
	if (p < shape.lo) return 0;
	if (p < shape.hi) return 1.0 / (shape.hi - shape.lo);
	if (shape.last) return 0;
	if (p < shape.next) return -1.0 / (shape.next - shape.hi);
	return 0;
}

struct Candidate
{
	double time = 0;
	int priority = 0;
};

void collectRoots(double p0, double m0, double p1, double m1, double dt, double level,
                  std::vector<double>& roots)
{
	const double a3 = 2 * p0 + dt * m0 - 2 * p1 + dt * m1;
	const double a2 = -3 * p0 - 2 * dt * m0 + 3 * p1 - dt * m1;
	const double a1 = dt * m0;
	const double a0 = p0 - level;

	// A polynomial which is constant on the whole segment is either a plateau
	// exactly on the level (no isolated interior event) or never reaches it.
	if (a3 == 0.0 && a2 == 0.0 && a1 == 0.0) return;

	auto f = [&](double s) { return ((a3 * s + a2) * s + a1) * s + a0; };

	const double A = 3 * a3;
	const double B = 2 * a2;
	const double C = a1;
	std::vector<double> crit;
	if (A == 0.0)
	{
		if (B != 0.0)
		{
			const double r = -C / B;
			if (r > 0 && r < 1) crit.push_back(r);
		}
	}
		else
		{
			const double disc = B * B - 4 * A * C;
			if (disc > 0)
			{
				const double sq = std::sqrt(disc);
				// Numerically stable quadratic roots.
				const double q = -0.5 * (B + (B >= 0 ? sq : -sq));
				double r1 = q / A;
				double r2 = C / q;
				if (r1 > r2) std::swap(r1, r2);
				if (r1 > 0 && r1 < 1) crit.push_back(r1);
				if (r2 > 0 && r2 < 1 && r2 != r1) crit.push_back(r2);
			}
			else if (disc == 0.0)
			{
				const double r = -B / (2 * A);
				if (r > 0 && r < 1) crit.push_back(r);
			}
		}
	std::sort(crit.begin(), crit.end());

	// Polish the critical points so tangency event times are accurate.
	for (double& r : crit)
	{
		for (int it = 0; it < 4; ++it)
		{
			const double d = (3 * a3 * r + 2 * a2) * r + a1;
			const double dd = 6 * a3 * r + 2 * a2;
			if (dd == 0.0) break;
			const double nr = r - d / dd;
			if (!(nr > 0 && nr < 1) || nr == r) break;
			r = nr;
		}
	}

	double scale = 1;
	scale = std::max(scale, std::fabs(level));
	scale = std::max(scale, std::fabs(p0));
	scale = std::max(scale, std::fabs(p1));
	scale = std::max(scale, std::fabs(dt * m0));
	scale = std::max(scale, std::fabs(dt * m1));
	const double value_tol = 1e-12 * scale;

	// Local extrema: a vanishing extremum is a tangency (an isolated event even
	// though there is no sign change). Sign changing extrema are simple roots
	// and are found below.
	for (double c : crit)
	{
		if (std::fabs(f(c)) <= value_tol) roots.push_back(c);
	}

	std::vector<double> pts;
	pts.push_back(0);
	for (double c : crit)
	{
		if (pts.empty() || c != pts.back()) pts.push_back(c);
	}
	pts.push_back(1);

	for (std::size_t i = 0; i + 1 < pts.size(); ++i)
	{
		double lo = pts[i];
		double hi = pts[i + 1];
		if (!(hi > lo)) continue;
		double flo = f(lo);
		double fhi = f(hi);
		if (flo == 0.0 && lo > 0 && lo < 1) roots.push_back(lo);
		if (fhi == 0.0 && hi > 0 && hi < 1) roots.push_back(hi);
		if ((flo < 0 && fhi > 0) || (flo > 0 && fhi < 0))
		{
			for (int it = 0; it < 200; ++it)
			{
				const double mid = 0.5 * (lo + hi);
				if (mid == lo || mid == hi) break;
				const double fm = f(mid);
				if (fm == 0.0)
				{
					lo = hi = mid;
					break;
				}
				if ((flo < 0) != (fm < 0))
				{
					hi = mid;
				}
				else
				{
					lo = mid;
					flo = fm;
				}
			}
			roots.push_back(0.5 * (lo + hi));
		}
	}
}

double midpoint(double a, double b)
{
	return a + (b - a) * 0.5;
}

} // namespace

void compileProgressiveMorph(const Geometry& geometry, const std::vector<MorphChannelTrack>& tracks,
                             double begin, double end, std::size_t max_keys, MorphBake& out)
{
	if (max_keys < 2) invalid("max_keys must be at least 2");
	if (!finite(begin) || !finite(end)) invalid("non-finite interval");
	if (begin < kTimeMin || begin > kTimeMax || end < kTimeMin || end > kTimeMax)
		invalid("interval out of range");
	if (!(begin < end)) invalid("empty interval");

	// ---- validate tracks independently of the geometry ----
	{
		for (const MorphChannelTrack& t : tracks)
		{
			if (t.keys.empty()) invalid("empty track");
			const std::vector<MorphKey>& k = t.keys;
			for (std::size_t i = 0; i < k.size(); ++i)
			{
				if (!finite(k[i].time) || !finite(k[i].percent) || !finite(k[i].in_slope) ||
				    !finite(k[i].out_slope))
					invalid("non-finite key");
				if (k[i].time < kTimeMin || k[i].time > kTimeMax) invalid("key time out of range");
				if (std::fabs(k[i].percent) > kValueLimit) invalid("percent out of range");
				if (std::fabs(k[i].in_slope) > kValueLimit ||
				    std::fabs(k[i].out_slope) > kValueLimit)
					invalid("slope out of range");
				if (i > 0 && !(k[i].time - k[i - 1].time >= kKeySpacing))
					invalid("key spacing too small");
			}
		}
	}

	const GeometryData& data = geometry.getGeometryData();
	const Vec3Attributes positions = data.getPositions();
	const int control_count = positions.values_count;
	const int corner_count = positions.count;
	if (control_count < 0 || corner_count < 0) invalid("invalid position data");
	if (control_count > 0 && !positions.values) invalid("missing positions");

	const BlendShape* blend = geometry.getBlendShape();
	const int channel_count = blend ? blend->getBlendShapeChannelCount() : 0;
	if (channel_count < 0) invalid("invalid blend shape");

	if (control_count == 0)
	{
		// Zero control points are only meaningful for a completely empty geometry.
		if (corner_count != 0) invalid("zero control points with face corners");
		if (channel_count != 0) invalid("zero control points with blend shapes");
		if (!tracks.empty()) invalid("tracks without blend shape");
	}

	// channels without a blend shape: no deformation, tracks must be empty
	if (!blend || channel_count == 0)
	{
		if (!tracks.empty()) invalid("tracks without blend shape channels");
		for (int i = 0; i < control_count; ++i)
		{
			const Vec3& v = positions.values[i];
			for (int a = 0; a < 3; ++a)
			{
				const double d = toDouble(v, a);
				if (!finite(d) || std::fabs(d) > kCoordLimit) invalid("position out of range");
			}
		}

		MorphBake result;
		result.base_positions.resize((std::size_t)control_count);
		for (int i = 0; i < control_count; ++i)
			result.base_positions[(std::size_t)i] = {(double)positions.values[i].x,
			                                         (double)positions.values[i].y,
			                                         (double)positions.values[i].z};
		result.times = {begin, end};
		result.values.assign(0, 0.0);
		result.in_tangent.assign(0, 0.0);
		result.out_tangent.assign(0, 0.0);
		out = std::move(result);
		return;
	}

	// ---- collect channels, thresholds and dense targets ----
	struct ChannelBuild
	{
		ChannelEval eval;
	};
	std::vector<ChannelBuild> channels((std::size_t)channel_count);
	std::vector<std::vector<DVec3>> targets;

	for (int ci = 0; ci < channel_count; ++ci)
	{
		const BlendShapeChannel* ch = blend->getBlendShapeChannel(ci);
		if (!ch) invalid("null blend shape channel");
		const int shape_count = ch->getShapeCount();
		if (shape_count < 1) invalid("channel without shapes");
		const int weight_count = ch->getFullWeightsCount();
		const double* weights = ch->getFullWeights();
		if (weight_count != shape_count) invalid("full weight count mismatch");
		if (weight_count > 0 && !weights) invalid("missing full weights");

		std::vector<double> thresholds((std::size_t)shape_count);
		for (int s = 0; s < shape_count; ++s)
		{
			const double w = weights[s];
			if (!finite(w) || std::fabs(w) > kValueLimit) invalid("threshold out of range");
			if (s == 0 && !(w >= 1)) invalid("first threshold below 1");
			if (s > 0 && !(w - weights[s - 1] >= 1)) invalid("thresholds not increasing");
			thresholds[(std::size_t)s] = w;
		}

		ChannelBuild& cb = channels[(std::size_t)ci];
		cb.eval.constant = ch->getDeformPercent();
		if (!finite(cb.eval.constant) || std::fabs(cb.eval.constant) > kValueLimit)
			invalid("deform percent out of range");
		cb.eval.shapes.resize((std::size_t)shape_count);
		for (int s = 0; s < shape_count; ++s)
		{
			const std::size_t target_index = targets.size();
			std::vector<DVec3> dense((std::size_t)control_count);
			const Shape* shape = ch->getShape(s);
			if (!shape) invalid("null shape");
			const int vcount = shape->getVertexCount();
			const int icount = shape->getIndexCount();
			if (vcount != icount) invalid("shape vertex/index count mismatch");
			if (vcount < 0) invalid("invalid shape count");
			const Vec3* verts = vcount > 0 ? shape->getVertices() : nullptr;
			const int* indices = icount > 0 ? shape->getIndices() : nullptr;
			if (vcount > 0 && (!verts || !indices)) invalid("missing shape data");
			std::vector<bool> used;
			if (vcount > 0) used.assign((std::size_t)control_count, false);
			for (int v = 0; v < vcount; ++v)
			{
				const int idx = indices[v];
				if (idx < 0 || idx >= control_count) invalid("shape index out of range");
				if (used[(std::size_t)idx]) invalid("duplicate shape index");
				used[(std::size_t)idx] = true;
				const Vec3& delta = verts[v];
				for (int a = 0; a < 3; ++a)
				{
					const double d = toDouble(delta, a);
					if (!finite(d) || std::fabs(d) > kCoordLimit) invalid("shape delta out of range");
				}
				dense[(std::size_t)idx] = {(double)delta.x, (double)delta.y, (double)delta.z};
			}
			targets.push_back(std::move(dense));

			ShapeDef& def = cb.eval.shapes[(std::size_t)s];
			def.target_index = target_index;
			def.lo = (s == 0) ? 0.0 : thresholds[(std::size_t)(s - 1)];
			def.hi = thresholds[(std::size_t)s];
			def.last = (s == shape_count - 1);
			def.next = def.last ? 0.0 : thresholds[(std::size_t)(s + 1)];
		}
	}

	// ---- match tracks to channels ----
	std::vector<bool> channel_tracked((std::size_t)channel_count, false);
	for (const MorphChannelTrack& t : tracks)
	{
		if (t.channel >= (std::size_t)channel_count) invalid("track channel out of range");
		if (channel_tracked[t.channel]) invalid("duplicate track channel");
		channel_tracked[t.channel] = true;
		channels[t.channel].eval.keys = &t.keys;
	}

	const std::size_t target_count = targets.size();

	// ---- gather the shared time axis ----
	std::vector<Candidate> candidates;
	candidates.push_back({begin, 3});
	candidates.push_back({end, 3});

	for (int ci = 0; ci < channel_count; ++ci)
	{
		const ChannelEval& eval = channels[(std::size_t)ci].eval;
		if (!eval.keys) continue;
		const std::vector<MorphKey>& k = *eval.keys;
		for (const MorphKey& key : k)
		{
			if (key.time >= begin && key.time <= end) candidates.push_back({key.time, 2});
		}
		if (k.size() < 2) continue;

		std::vector<double> levels;
		levels.push_back(0.0);
		for (const ShapeDef& shape : eval.shapes) levels.push_back(shape.hi);

		for (std::size_t j = 0; j + 1 < k.size(); ++j)
		{
			const double t0 = k[j].time;
			const double t1 = k[j + 1].time;
			if (t1 < begin || t0 > end) continue;
			const double dt = t1 - t0;
			for (double level : levels)
			{
				std::vector<double> roots;
				collectRoots(k[j].percent, k[j].out_slope, k[j + 1].percent,
				             k[j + 1].in_slope, dt, level, roots);
				for (double s : roots)
				{
					if (!(s > 0 && s < 1)) continue;
					const double t = t0 + s * dt;
					if (t >= begin && t <= end) candidates.push_back({t, 1});
				}
			}
		}
	}

	std::sort(candidates.begin(), candidates.end(),
	          [](const Candidate& a, const Candidate& b) { return a.time < b.time; });

	std::vector<double> times;
	{
		std::size_t i = 0;
		while (i < candidates.size())
		{
			std::size_t j = i + 1;
			double best = candidates[i].time;
			int best_priority = candidates[i].priority;
			while (j < candidates.size() && candidates[j].time - candidates[j - 1].time <= kEventMerge)
			{
				if (candidates[j].priority > best_priority)
				{
					best_priority = candidates[j].priority;
					best = candidates[j].time;
				}
				++j;
			}
			times.push_back(best);
			i = j;
		}
	}

	if (times.size() > max_keys) throw std::length_error("max_keys budget exceeded");

	// ---- evaluate values and one sided tangents ----
	MorphBake result;
	result.base_positions.resize((std::size_t)control_count);
	for (int i = 0; i < control_count; ++i)
	{
		const Vec3& v = positions.values[i];
		const double x = (double)v.x;
		const double y = (double)v.y;
		const double z = (double)v.z;
		if (!finite(x) || !finite(y) || !finite(z) || std::fabs(x) > kCoordLimit ||
		    std::fabs(y) > kCoordLimit || std::fabs(z) > kCoordLimit)
			invalid("position out of range");
		result.base_positions[(std::size_t)i] = {x, y, z};
	}
	result.targets = std::move(targets);
	result.times = times;

	const std::size_t ntimes = times.size();
	result.values.assign(ntimes * target_count, 0.0);
	result.in_tangent.assign(ntimes * target_count, 0.0);
	result.out_tangent.assign(ntimes * target_count, 0.0);

	for (std::size_t ti = 0; ti < ntimes; ++ti)
	{
		const double t = times[ti];
		for (int ci = 0; ci < channel_count; ++ci)
		{
			const ChannelEval& eval = channels[(std::size_t)ci].eval;
			const double p = eval.value(t);

			double p_left = 0;
			double p_right = 0;
			double band_left = p;
			double band_right = p;
			const bool has_left = ti > 0;
			const bool has_right = ti + 1 < ntimes;
			if (has_left)
			{
				p_left = eval.derivative(t, -1);
				band_left = eval.value(midpoint(times[ti - 1], t));
			}
			if (has_right)
			{
				p_right = eval.derivative(t, 1);
				band_right = eval.value(midpoint(t, times[ti + 1]));
			}

			for (const ShapeDef& shape : eval.shapes)
			{
				const std::size_t idx = ti * target_count + shape.target_index;
				result.values[idx] = weightValue(shape, p);
				// Global first in tangent and last out tangent stay zero.
				result.in_tangent[idx] = has_left ? weightSlope(shape, band_left) * p_left : 0.0;
				result.out_tangent[idx] = has_right ? weightSlope(shape, band_right) * p_right : 0.0;
			}
		}
	}

	out = std::move(result);
}

} // namespace ofbx
