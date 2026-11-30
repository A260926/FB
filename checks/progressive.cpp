// Progressive blend shape compiler checks.
//
// The fixtures are small text FBX streams generated in memory so that every
// threshold used by a check is obtained through a real load and the new
// BlendShapeChannel query instead of being assumed by the test.
#include "task_support/check.h"
#include "ofbx.h"
#include "ofbx_morph.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr double kTimeTol = 1e-10;
constexpr double kWeightTol = 1e-8;

// ---------------------------------------------------------------- fixtures

struct ShapeSpec
{
	std::vector<int> indices;
	std::vector<double> deltas; // 3 per index
};

struct ChannelSpec
{
	double deform = 0;
	std::vector<double> weights;
	std::vector<ShapeSpec> shapes;
	bool write_weights = true;
};

struct GeoSpec
{
	std::vector<double> positions;       // 3 per control point
	std::vector<int> polygon_indices;    // negative encodes the last corner
};

std::string number(double v)
{
	std::ostringstream out;
	out.precision(17);
	out << v;
	return out.str();
}

std::string join(const std::vector<double>& values)
{
	std::string out;
	for (std::size_t i = 0; i < values.size(); ++i)
	{
		if (i) out += ',';
		out += number(values[i]);
	}
	return out;
}

std::string join(const std::vector<int>& values)
{
	std::string out;
	for (std::size_t i = 0; i < values.size(); ++i)
	{
		if (i) out += ',';
		out += std::to_string(values[i]);
	}
	return out;
}

std::string buildFbx(const GeoSpec& geo, const std::vector<ChannelSpec>& channels)
{
	std::ostringstream s;
	s << "; FBX 7.4.0 project file\n";
	s << "FBXHeaderExtension:  {\n FBXHeaderVersion: 1003\n FBXVersion: 7400\n}\n";
	s << "Objects:  {\n";
	s << " Geometry: 1, \"Geometry::mesh\", \"Mesh\" {\n";
	if (!geo.positions.empty())
		s << "  Vertices: *" << geo.positions.size() << " { a: " << join(geo.positions) << " }\n";
	if (!geo.polygon_indices.empty())
		s << "  PolygonVertexIndex: *" << geo.polygon_indices.size() << " { a: "
		  << join(geo.polygon_indices) << " }\n";
	s << " }\n";
	s << " Model: 2, \"Model::mesh\", \"Mesh\" {\n  Version: 232\n }\n";

	const int channel_base = 4;
	int next_shape = channel_base + (int)channels.size();

	if (!channels.empty())
	{
		s << " Deformer: 3, \"Deformer::blend\", \"BlendShape\" {\n  Version: 100\n }\n";
	}

	std::vector<std::vector<int>> shape_ids(channels.size());
	for (std::size_t ci = 0; ci < channels.size(); ++ci)
	{
		const ChannelSpec& ch = channels[ci];
		s << " Deformer: " << (channel_base + (int)ci)
		  << ", \"SubDeformer::channel\", \"BlendShapeChannel\" {\n  Version: 100\n";
		s << "  DeformPercent: " << number(ch.deform) << "\n";
		if (ch.write_weights && !ch.weights.empty())
			s << "  FullWeights: *" << ch.weights.size() << " { a: " << join(ch.weights) << " }\n";
		s << " }\n";
		shape_ids[ci].resize(ch.shapes.size());
		for (std::size_t si = 0; si < ch.shapes.size(); ++si) shape_ids[ci][si] = next_shape++;
	}

	for (std::size_t ci = 0; ci < channels.size(); ++ci)
	{
		for (std::size_t si = 0; si < channels[ci].shapes.size(); ++si)
		{
			const ShapeSpec& shape = channels[ci].shapes[si];
			s << " Geometry: " << shape_ids[ci][si] << ", \"Geometry::shape\", \"Shape\" {\n";
			s << "  Version: 100\n";
			if (!shape.indices.empty())
			{
				s << "  Indexes: *" << shape.indices.size() << " { a: " << join(shape.indices) << " }\n";
				s << "  Vertices: *" << shape.deltas.size() << " { a: " << join(shape.deltas) << " }\n";
			}
			s << " }\n";
		}
	}
	s << "}\n";
	s << "Connections:  {\n";
	s << " C: \"OO\",1,2\n";
	s << " C: \"OO\",2,0\n";
	if (!channels.empty())
	{
		s << " C: \"OO\",3,1\n";
		for (std::size_t ci = 0; ci < channels.size(); ++ci)
		{
			s << " C: \"OO\"," << (channel_base + (int)ci) << ",3\n";
			for (int sid : shape_ids[ci]) s << " C: \"OO\"," << sid << ',' << (channel_base + (int)ci) << "\n";
		}
	}
	s << "}\n";
	return s.str();
}

struct SceneDeleter
{
	void operator()(ofbx::IScene* scene) const
	{
		if (scene) scene->destroy();
	}
};

using ScenePtr = std::unique_ptr<ofbx::IScene, SceneDeleter>;

ScenePtr loadText(const std::string& text)
{
	ofbx::IScene* scene = ofbx::load((const ofbx::u8*)text.data(), text.size(), 0);
	if (!scene) throw std::runtime_error(ofbx::getError());
	return ScenePtr(scene);
}

GeoSpec quadGeometry()
{
	GeoSpec geo;
	geo.positions = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1};
	geo.polygon_indices = {0, 1, 2, -4};
	return geo;
}

std::vector<ofbx::MorphKey> makeKeys(std::initializer_list<ofbx::MorphKey> keys)
{
	return std::vector<ofbx::MorphKey>(keys);
}

// ------------------------------------------------------------ reference math

struct RefShape
{
	std::vector<int> indices;
	std::vector<double> deltas;
};

struct RefChannel
{
	double deform = 0;
	bool tracked = false;
	std::vector<ofbx::MorphKey> keys;
	std::vector<double> thresholds;
	std::vector<RefShape> shapes;
};

std::vector<RefChannel> collectReference(const ofbx::Geometry& geometry,
                                         const std::vector<ofbx::MorphChannelTrack>& tracks)
{
	std::vector<RefChannel> result;
	const ofbx::BlendShape* blend = geometry.getBlendShape();
	if (!blend) return result;
	for (int ci = 0; ci < blend->getBlendShapeChannelCount(); ++ci)
	{
		const ofbx::BlendShapeChannel* channel = blend->getBlendShapeChannel(ci);
		RefChannel ref;
		ref.deform = channel->getDeformPercent();
		ref.thresholds.assign(channel->getFullWeights(),
		                      channel->getFullWeights() + channel->getFullWeightsCount());
		for (int si = 0; si < channel->getShapeCount(); ++si)
		{
			const ofbx::Shape* shape = channel->getShape(si);
			RefShape rs;
			for (int v = 0; v < shape->getIndexCount(); ++v)
			{
				rs.indices.push_back(shape->getIndices()[v]);
				rs.deltas.push_back((double)shape->getVertices()[v].x);
				rs.deltas.push_back((double)shape->getVertices()[v].y);
				rs.deltas.push_back((double)shape->getVertices()[v].z);
			}
			ref.shapes.push_back(std::move(rs));
		}
		for (const ofbx::MorphChannelTrack& track : tracks)
		{
			if (track.channel == (std::size_t)ci)
			{
				ref.tracked = true;
				ref.keys = track.keys;
			}
		}
		result.push_back(std::move(ref));
	}
	return result;
}

double hermite(double p0, double m0, double p1, double m1, double dt, double s)
{
	const double s2 = s * s;
	const double s3 = s2 * s;
	return (2 * s3 - 3 * s2 + 1) * p0 + (s3 - 2 * s2 + s) * dt * m0 +
	       (-2 * s3 + 3 * s2) * p1 + (s3 - s2) * dt * m1;
}

double refPercent(const std::vector<ofbx::MorphKey>& keys, double t)
{
	if (keys.size() == 1) return keys[0].percent;
	if (t <= keys.front().time) return keys.front().percent;
	if (t >= keys.back().time) return keys.back().percent;
	std::size_t j = 0;
	while (j + 2 < keys.size() && keys[j + 1].time <= t) ++j;
	const double dt = keys[j + 1].time - keys[j].time;
	return hermite(keys[j].percent, keys[j].out_slope, keys[j + 1].percent,
	               keys[j + 1].in_slope, dt, (t - keys[j].time) / dt);
}

double refWeight(const RefChannel& channel, std::size_t shape, double percent)
{
	if (percent <= 0) return 0;
	const std::size_t last = channel.shapes.size() - 1;
	const double lo = shape == 0 ? 0.0 : channel.thresholds[shape - 1];
	const double hi = channel.thresholds[shape];
	if (percent <= lo) return 0;
	if (percent <= hi) return (percent - lo) / (hi - lo);
	if (shape == last) return 1;
	const double next = channel.thresholds[shape + 1];
	if (percent < next) return (next - percent) / (next - hi);
	return 0;
}

struct P3
{
	double x, y, z;
};

std::vector<P3> refPositions(const std::vector<RefChannel>& channels, const std::vector<P3>& base, double t)
{
	std::vector<P3> positions = base;
	for (const RefChannel& channel : channels)
	{
		const double percent = channel.tracked ? refPercent(channel.keys, t) : channel.deform;
		for (std::size_t si = 0; si < channel.shapes.size(); ++si)
		{
			const double w = refWeight(channel, si, percent);
			if (w == 0) continue;
			const RefShape& shape = channel.shapes[si];
			for (std::size_t k = 0; k < shape.indices.size(); ++k)
			{
				P3& p = positions[(std::size_t)shape.indices[k]];
				p.x += w * shape.deltas[k * 3 + 0];
				p.y += w * shape.deltas[k * 3 + 1];
				p.z += w * shape.deltas[k * 3 + 2];
			}
		}
	}
	return positions;
}

// ------------------------------------------------------------ playback math

std::size_t targetCount(const ofbx::MorphBake& bake)
{
	return bake.targets.size();
}

double playWeight(const ofbx::MorphBake& bake, std::size_t target, double t)
{
	const std::size_t count = targetCount(bake);
	if (bake.times.empty() || count == 0) return 0;
	if (t <= bake.times.front()) return bake.values[target];
	if (t >= bake.times.back()) return bake.values[(bake.times.size() - 1) * count + target];
	const std::vector<double>::const_iterator it =
	    std::upper_bound(bake.times.begin(), bake.times.end(), t);
	std::size_t i = (std::size_t)(it - bake.times.begin());
	if (i == 0) i = 1;
	if (i >= bake.times.size()) i = bake.times.size() - 1;
	--i;
	const double dt = bake.times[i + 1] - bake.times[i];
	return hermite(bake.values[i * count + target], bake.out_tangent[i * count + target],
	               bake.values[(i + 1) * count + target], bake.in_tangent[(i + 1) * count + target],
	               dt, (t - bake.times[i]) / dt);
}

std::vector<P3> playPositions(const ofbx::MorphBake& bake, double t)
{
	const std::size_t count = targetCount(bake);
	std::vector<P3> positions;
	positions.reserve(bake.base_positions.size());
	for (const ofbx::DVec3& p : bake.base_positions) positions.push_back({p.x, p.y, p.z});
	for (std::size_t target = 0; target < count; ++target)
	{
		const double w = playWeight(bake, target, t);
		const std::vector<ofbx::DVec3>& delta = bake.targets[target];
		for (std::size_t v = 0; v < delta.size(); ++v)
		{
			positions[v].x += w * delta[v].x;
			positions[v].y += w * delta[v].y;
			positions[v].z += w * delta[v].z;
		}
	}
	return positions;
}

std::vector<P3> baseFromScene(const ofbx::Geometry& geometry)
{
	const ofbx::Vec3Attributes positions = geometry.getGeometryData().getPositions();
	std::vector<P3> base;
	for (int i = 0; i < positions.values_count; ++i)
		base.push_back({(double)positions.values[i].x, (double)positions.values[i].y,
		                (double)positions.values[i].z});
	return base;
}

std::vector<double> sampleTimes(const ofbx::MorphBake& bake, double begin, double end)
{
	std::vector<double> samples;
	for (std::size_t i = 0; i < bake.times.size(); ++i) samples.push_back(bake.times[i]);
	for (std::size_t i = 0; i + 1 < bake.times.size(); ++i)
	{
		const double a = bake.times[i];
		const double b = bake.times[i + 1];
		for (int k = 1; k < 4; ++k) samples.push_back(a + (b - a) * (k / 4.0));
	}
	for (int k = 0; k <= 40; ++k) samples.push_back(begin + (end - begin) * (k / 40.0));
	std::sort(samples.begin(), samples.end());
	samples.erase(std::unique(samples.begin(), samples.end()), samples.end());
	return samples;
}

bool comparePlayback(const ofbx::MorphBake& bake, const std::vector<RefChannel>& reference,
                     const std::vector<P3>& base, double begin, double end)
{
	const std::size_t count = targetCount(bake);
	if (count != [&] {
		    std::size_t n = 0;
		    for (const RefChannel& c : reference) n += c.shapes.size();
		    return n;
	    }())
		return false;

	const std::vector<double> samples = sampleTimes(bake, begin, end);
	for (double t : samples)
	{
		const std::vector<P3> expected = refPositions(reference, base, t);
		const std::vector<P3> actual = playPositions(bake, t);
		if (actual.size() != expected.size()) return false;

		// per vertex tolerance based on the total delta magnitude
		for (std::size_t v = 0; v < expected.size(); ++v)
		{
			double sum = 0;
			for (const std::vector<ofbx::DVec3>& target : bake.targets)
				sum += std::sqrt(target[v].x * target[v].x + target[v].y * target[v].y +
				                 target[v].z * target[v].z);
			const double tol = 1e-8 * std::max(1.0, sum);
			if (!std::isfinite(actual[v].x) || !std::isfinite(actual[v].y) ||
			    !std::isfinite(actual[v].z))
				return false;
			if (std::fabs(actual[v].x - expected[v].x) > tol ||
			    std::fabs(actual[v].y - expected[v].y) > tol ||
			    std::fabs(actual[v].z - expected[v].z) > tol)
				return false;
		}

		std::size_t target = 0;
		for (const RefChannel& channel : reference)
		{
			const double percent = channel.tracked ? refPercent(channel.keys, t) : channel.deform;
			for (std::size_t si = 0; si < channel.shapes.size(); ++si, ++target)
			{
				const double expected_weight = refWeight(channel, si, percent);
				const double actual_weight = playWeight(bake, target, t);
				if (!std::isfinite(actual_weight)) return false;
				if (std::fabs(actual_weight - expected_weight) > kWeightTol) return false;
			}
		}
	}
	return true;
}

// ------------------------------------------------------------- test helpers

bool hasTime(const ofbx::MorphBake& bake, double time)
{
	for (double t : bake.times)
		if (std::fabs(t - time) <= kTimeTol) return true;
	return false;
}

bool strictlyIncreasing(const std::vector<double>& times)
{
	for (std::size_t i = 1; i < times.size(); ++i)
		if (!(times[i] > times[i - 1])) return false;
	return true;
}

bool allFinite(const std::vector<double>& values)
{
	for (double v : values)
		if (!std::isfinite(v)) return false;
	return true;
}

ofbx::MorphBake sentinelBake()
{
	ofbx::MorphBake bake;
	bake.base_positions = {{1, 2, 3}};
	bake.targets = {{{4, 5, 6}}};
	bake.times = {7, 8};
	bake.values = {9};
	bake.in_tangent = {10};
	bake.out_tangent = {11};
	return bake;
}

bool isSentinel(const ofbx::MorphBake& bake)
{
	return bake.base_positions.size() == 1 && bake.base_positions[0].x == 1 &&
	       bake.base_positions[0].y == 2 && bake.base_positions[0].z == 3 &&
	       bake.targets.size() == 1 && bake.targets[0].size() == 1 &&
	       bake.targets[0][0].x == 4 && bake.targets[0][0].y == 5 &&
	       bake.targets[0][0].z == 6 && bake.times.size() == 2 && bake.times[0] == 7 &&
	       bake.times[1] == 8 && bake.values.size() == 1 && bake.values[0] == 9 &&
	       bake.in_tangent.size() == 1 && bake.in_tangent[0] == 10 &&
	       bake.out_tangent.size() == 1 && bake.out_tangent[0] == 11;
}

enum class ThrowKind
{
	NONE,
	INVALID,
	LENGTH
};

template <typename F>
ThrowKind throwKind(F fn)
{
	try
	{
		fn();
	}
	catch (const std::length_error&)
	{
		return ThrowKind::LENGTH;
	}
	catch (const std::invalid_argument&)
	{
		return ThrowKind::INVALID;
	}
	catch (...)
	{
		return ThrowKind::NONE;
	}
	return ThrowKind::NONE;
}

// A channel used by several checks: thresholds 25 / 60 / 100, sparse targets.
ChannelSpec progressiveChannel()
{
	ChannelSpec channel;
	channel.deform = 0;
	channel.weights = {25, 60, 100};
	{
		ShapeSpec s;
		s.indices = {1};
		s.deltas = {0, 0, 2};
		channel.shapes.push_back(s);
	}
	{
		ShapeSpec s;
		s.indices = {2};
		s.deltas = {0, 4, 0};
		channel.shapes.push_back(s);
	}
	{
		ShapeSpec s;
		s.indices = {0, 3};
		s.deltas = {5, 0, 0, 0, 0, -3};
		channel.shapes.push_back(s);
	}
	return channel;
}

// One shape with the given threshold; used by the event checks.
GeoSpec pointGeometry()
{
	GeoSpec geo;
	geo.positions = {0, 0, 0, 1, 0, 0, 0, 1, 0};
	geo.polygon_indices = {0, 1, -3};
	return geo;
}

ChannelSpec singleShapeChannel(double threshold)
{
	ChannelSpec channel;
	channel.weights = {threshold};
	ShapeSpec shape;
	shape.indices = {1};
	shape.deltas = {0, 0, 2};
	channel.shapes.push_back(shape);
	return channel;
}

// ---------------------------------------------------------------- cases: events

int caseEventThreeCrossings()
{
	// Hermite percent 100*s^3 - 150*s^2 + 66*s + 32 crosses 40 at 0.2, 0.5, 0.8.
	const GeoSpec geo = pointGeometry();
	std::vector<ChannelSpec> channels = {singleShapeChannel(40)};
	ScenePtr scene = loadText(buildFbx(geo, channels));
	const ofbx::Geometry* geometry = scene->getGeometry(0);
	TASK_CHECK(geometry != nullptr);
	TASK_CHECK(geometry->getBlendShape() != nullptr);
	const ofbx::BlendShapeChannel* channel = geometry->getBlendShape()->getBlendShapeChannel(0);
	TASK_CHECK(channel->getFullWeightsCount() == 1);
	TASK_CHECK(channel->getFullWeights()[0] == 40);

	ofbx::MorphChannelTrack track;
	track.channel = 0;
	track.keys = makeKeys({{0, 32, 0, 66}, {1, 48, 66, 0}});
	ofbx::MorphBake bake;
	ofbx::compileProgressiveMorph(*geometry, {track}, 0, 1, 64, bake);

	TASK_CHECK(bake.times.size() == 5);
	TASK_CHECK(strictlyIncreasing(bake.times));
	TASK_CHECK(bake.times.front() == 0 && bake.times.back() == 1);
	TASK_CHECK(hasTime(bake, 0.2));
	TASK_CHECK(hasTime(bake, 0.5));
	TASK_CHECK(hasTime(bake, 0.8));
	TASK_CHECK(allFinite(bake.values) && allFinite(bake.in_tangent) && allFinite(bake.out_tangent));
	return 0;
}

int caseEventTangency()
{
	// 100*s^3 - 120*s^2 + 45*s - 5 = 100*(s - 0.2)*(s - 0.5)^2 touches the
	// threshold 40 at 0.5 without changing sign and crosses it at 0.2.
	const GeoSpec geo = pointGeometry();
	std::vector<ChannelSpec> channels = {singleShapeChannel(40)};
	ScenePtr scene = loadText(buildFbx(geo, channels));
	const ofbx::Geometry* geometry = scene->getGeometry(0);
	TASK_CHECK(geometry && geometry->getBlendShape());

	ofbx::MorphChannelTrack track;
	track.channel = 0;
	track.keys = makeKeys({{0, 35, 0, 45}, {1, 60, 105, 0}});
	ofbx::MorphBake bake;
	ofbx::compileProgressiveMorph(*geometry, {track}, 0, 1, 64, bake);

	// 0, 0.2, 0.5 (the tangency), 1
	TASK_CHECK(bake.times.size() == 4);
	TASK_CHECK(strictlyIncreasing(bake.times));
	TASK_CHECK(hasTime(bake, 0.2));
	TASK_CHECK(hasTime(bake, 0.5));

	// The tangency key must still play the true deformation on both sides.
	const std::vector<RefChannel> reference = collectReference(*geometry, {track});
	TASK_CHECK(comparePlayback(bake, reference, baseFromScene(*geometry), 0, 1));
	return 0;
}

int caseEventPlateau()
{
	// The percent curve is identically equal to the first threshold on the whole
	// span; the threshold segment must not generate interior events.
	const GeoSpec geo = pointGeometry();
	ChannelSpec channel;
	channel.weights = {30, 70};
	ShapeSpec s0;
	s0.indices = {1};
	s0.deltas = {0, 0, 2};
	channel.shapes.push_back(s0);
	ShapeSpec s1;
	s1.indices = {2};
	s1.deltas = {0, 3, 0};
	channel.shapes.push_back(s1);
	std::vector<ChannelSpec> channels = {channel};
	ScenePtr scene = loadText(buildFbx(geo, channels));
	const ofbx::Geometry* geometry = scene->getGeometry(0);
	TASK_CHECK(geometry && geometry->getBlendShape());

	ofbx::MorphChannelTrack track;
	track.channel = 0;
	track.keys = makeKeys({{0, 30, 0, 0}, {1, 30, 0, 0}});
	ofbx::MorphBake bake;
	ofbx::compileProgressiveMorph(*geometry, {track}, 0, 1, 64, bake);

	TASK_CHECK(bake.times.size() == 2);
	TASK_CHECK(bake.times[0] == 0 && bake.times[1] == 1);

	// Constant percent 30: target 0 is exactly at full weight, target 1 is zero.
	TASK_CHECK(bake.values.size() == 4);
	TASK_CHECK(std::fabs(bake.values[0] - 1) <= kWeightTol);
	TASK_CHECK(std::fabs(bake.values[1]) <= kWeightTol);
	TASK_CHECK(std::fabs(bake.values[2] - 1) <= kWeightTol);
	TASK_CHECK(std::fabs(bake.values[3]) <= kWeightTol);
	return 0;
}

int caseEventInterleaved()
{
	// Channel 0 crosses 40 at 0.2 / 0.5 / 0.8, channel 1 at 0.1 / 0.35 / 0.6.
	const GeoSpec geo = quadGeometry();
	ChannelSpec c0;
	c0.weights = {40};
	ShapeSpec s0;
	s0.indices = {1};
	s0.deltas = {0, 0, 2};
	c0.shapes.push_back(s0);
	ChannelSpec c1;
	c1.weights = {40};
	ShapeSpec s1;
	s1.indices = {2};
	s1.deltas = {0, 4, 0};
	c1.shapes.push_back(s1);
	ScenePtr scene = loadText(buildFbx(geo, {c0, c1}));
	const ofbx::Geometry* geometry = scene->getGeometry(0);
	TASK_CHECK(geometry && geometry->getBlendShape());
	TASK_CHECK(geometry->getBlendShape()->getBlendShapeChannelCount() == 2);

	ofbx::MorphChannelTrack t0;
	t0.channel = 0;
	t0.keys = makeKeys({{0, 32, 0, 66}, {1, 48, 66, 0}});
	ofbx::MorphChannelTrack t1;
	t1.channel = 1;
	t1.keys = makeKeys({{0, 37.9, 0, 30.5}, {1, 63.4, 120.5, 0}});
	ofbx::MorphBake bake;
	ofbx::compileProgressiveMorph(*geometry, {t0, t1}, 0, 1, 64, bake);

	TASK_CHECK(bake.times.size() == 8);
	TASK_CHECK(strictlyIncreasing(bake.times));
	const double expected[] = {0, 0.1, 0.2, 0.35, 0.5, 0.6, 0.8, 1};
	for (double e : expected) TASK_CHECK(hasTime(bake, e));
	// Both channels are recomputed onto the merged axis, so the playback must
	// match the true percent at the other channel's event times as well.
	const std::vector<RefChannel> reference = collectReference(*geometry, {t0, t1});
	TASK_CHECK(comparePlayback(bake, reference, baseFromScene(*geometry), 0, 1));
	return 0;
}

int caseEventCoincidentChannels()
{
	// Two channels whose events fall on exactly the same real time: the shared
	// axis keeps one key and the playback of both channels stays exact.
	const GeoSpec geo = quadGeometry();
	ChannelSpec c0;
	c0.weights = {40};
	ShapeSpec s0;
	s0.indices = {1};
	s0.deltas = {0, 0, 2};
	c0.shapes.push_back(s0);
	ChannelSpec c1;
	c1.weights = {40};
	ShapeSpec s1;
	s1.indices = {2};
	s1.deltas = {0, 4, 0};
	c1.shapes.push_back(s1);
	ScenePtr scene = loadText(buildFbx(geo, {c0, c1}));
	const ofbx::Geometry* geometry = scene->getGeometry(0);
	TASK_CHECK(geometry && geometry->getBlendShape());

	ofbx::MorphChannelTrack t0;
	t0.channel = 0;
	t0.keys = makeKeys({{0, 32, 0, 66}, {1, 48, 66, 0}});
	ofbx::MorphChannelTrack t1;
	t1.channel = 1;
	t1.keys = makeKeys({{0, 32, 0, 66}, {1, 48, 66, 0}}); // identical events
	ofbx::MorphBake bake;
	ofbx::compileProgressiveMorph(*geometry, {t0, t1}, 0, 1, 64, bake);

	TASK_CHECK(bake.times.size() == 5);
	TASK_CHECK(hasTime(bake, 0.2) && hasTime(bake, 0.5) && hasTime(bake, 0.8));
	const std::vector<RefChannel> reference = collectReference(*geometry, {t0, t1});
	TASK_CHECK(comparePlayback(bake, reference, baseFromScene(*geometry), 0, 1));
	return 0;
}

int caseEventClipped()
{
	// The same three-crossing curve, clipped to [0.25, 0.75]: only the 0.5 root
	// and the new endpoints survive.
	const GeoSpec geo = pointGeometry();
	std::vector<ChannelSpec> channels = {singleShapeChannel(40)};
	ScenePtr scene = loadText(buildFbx(geo, channels));
	const ofbx::Geometry* geometry = scene->getGeometry(0);
	TASK_CHECK(geometry && geometry->getBlendShape());

	ofbx::MorphChannelTrack track;
	track.channel = 0;
	track.keys = makeKeys({{0, 32, 0, 66}, {1, 48, 66, 0}});
	ofbx::MorphBake bake;
	ofbx::compileProgressiveMorph(*geometry, {track}, 0.25, 0.75, 64, bake);

	TASK_CHECK(bake.times.size() == 3);
	TASK_CHECK(bake.times[0] == 0.25 && bake.times[1] == 0.5 && bake.times[2] == 0.75);
	TASK_CHECK(strictlyIncreasing(bake.times));
	return 0;
}

// ----------------------------------------------------------- cases: deformation

int caseDeformTwoChannels()
{
	// Two channels with different sparse shapes. Channel 0 has three shapes and
	// a track with different slopes on the two sides of its middle key;
	// channel 1 has no track and uses DeformPercent.
	GeoSpec geo = quadGeometry();
	ChannelSpec c0 = progressiveChannel();
	ChannelSpec c1;
	c1.deform = 55;
	c1.weights = {40, 80};
	{
		ShapeSpec s;
		s.indices = {0};
		s.deltas = {2, 0, 0};
		c1.shapes.push_back(s);
	}
	{
		ShapeSpec s;
		s.indices = {2, 3};
		s.deltas = {0, 0, 2, 0, -1, 0};
		c1.shapes.push_back(s);
	}

	ScenePtr scene = loadText(buildFbx(geo, {c0, c1}));
	const ofbx::Geometry* geometry = scene->getGeometry(0);
	TASK_CHECK(geometry && geometry->getBlendShape());
	TASK_CHECK(geometry->getBlendShape()->getBlendShapeChannelCount() == 2);

	const ofbx::BlendShapeChannel* loaded = geometry->getBlendShape()->getBlendShapeChannel(0);
	TASK_CHECK(loaded->getFullWeightsCount() == 3);
	TASK_CHECK(loaded->getFullWeights()[0] == 25);
	TASK_CHECK(loaded->getFullWeights()[1] == 60);
	TASK_CHECK(loaded->getFullWeights()[2] == 100);

	ofbx::MorphChannelTrack track;
	track.channel = 0;
	track.keys = makeKeys({{0, 10, 0, 200}, {0.35, 85, -200, 300}, {0.75, 45, 100, -100}, {1, 120, 0, 0}});
	ofbx::MorphBake bake;
	ofbx::compileProgressiveMorph(*geometry, {track}, 0.1, 0.9, 256, bake);

	TASK_CHECK(bake.base_positions.size() == 4);
	TASK_CHECK(bake.targets.size() == 5);
	for (const std::vector<ofbx::DVec3>& target : bake.targets) TASK_CHECK(target.size() == 4);
	TASK_CHECK(bake.values.size() == bake.times.size() * bake.targets.size());
	TASK_CHECK(bake.in_tangent.size() == bake.values.size());
	TASK_CHECK(bake.out_tangent.size() == bake.values.size());
	TASK_CHECK(bake.times.front() == 0.1 && bake.times.back() == 0.9);

	// An untracked channel must not contribute events: changing its
	// DeformPercent leaves the shared axis untouched.
	{
		GeoSpec other_geo = geo;
		ChannelSpec other_c0 = progressiveChannel();
		ChannelSpec other_c1 = c1;
		other_c1.deform = 5;
		ScenePtr other_scene = loadText(buildFbx(other_geo, {other_c0, other_c1}));
		const ofbx::Geometry* other = other_scene->getGeometry(0);
		ofbx::MorphBake other_bake;
		ofbx::compileProgressiveMorph(*other, {track}, 0.1, 0.9, 256, other_bake);
		TASK_CHECK(other_bake.times == bake.times);
	}

	const std::vector<RefChannel> reference = collectReference(*geometry, {track});
	TASK_CHECK(comparePlayback(bake, reference, baseFromScene(*geometry), 0.1, 0.9));
	return 0;
}

int caseDeformCornerVersusControl()
{
	// The face-corner stream deliberately references the same control point more
	// than once; shape indices are control point ids and must not be treated as
	// face-corner ids.
	GeoSpec geo;
	geo.positions = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1};
	// Negative index marks the last corner; -3 encodes control point 2 and -2
	// control point 1. Corner 5 is control point 1 again, so corner ids and
	// control ids disagree.
	geo.polygon_indices = {0, 1, -3, 0, 3, -2};
	ChannelSpec channel;
	channel.deform = 25;
	channel.weights = {50};
	ShapeSpec shape;
	shape.indices = {1, 3};
	shape.deltas = {0, 0, 7, 1, 0, 0};
	channel.shapes.push_back(shape);

	ScenePtr scene = loadText(buildFbx(geo, {channel}));
	const ofbx::Geometry* geometry = scene->getGeometry(0);
	TASK_CHECK(geometry && geometry->getBlendShape());
	const ofbx::Vec3Attributes positions = geometry->getGeometryData().getPositions();
	TASK_CHECK(positions.values_count == 4);
	TASK_CHECK(positions.count == 6);

	ofbx::MorphBake bake;
	ofbx::compileProgressiveMorph(*geometry, {}, 0, 1, 8, bake);
	TASK_CHECK(bake.base_positions.size() == 4);
	TASK_CHECK(bake.targets.size() == 1);
	TASK_CHECK(bake.targets[0].size() == 4);
	TASK_CHECK(bake.targets[0][1].z == 7);
	TASK_CHECK(bake.targets[0][3].x == 1);
	// DeformPercent 25 against threshold 50 gives half of the delta.
	TASK_CHECK(std::fabs(playWeight(bake, 0, 0.5) - 0.5) <= kWeightTol);
	const std::vector<P3> frame = playPositions(bake, 0.5);
	TASK_CHECK(std::fabs(frame.size() - 4.0) <= 0.0);
	TASK_CHECK(std::fabs(frame[1].z - 3.5) <= 1e-9);
	TASK_CHECK(std::fabs(frame[3].x - 0.5) <= 1e-9);
	return 0;
}

int caseDeformOutsideDomain()
{
	// Keys live in [0.25, 0.75] while the conversion interval is [0, 1], so the
	// percent is constant at both ends.
	const GeoSpec geo = pointGeometry();
	std::vector<ChannelSpec> channels = {singleShapeChannel(40)};
	ScenePtr scene = loadText(buildFbx(geo, channels));
	const ofbx::Geometry* geometry = scene->getGeometry(0);
	TASK_CHECK(geometry && geometry->getBlendShape());

	ofbx::MorphChannelTrack track;
	track.channel = 0;
	track.keys = makeKeys({{0.25, 20, 0, 0}, {0.75, 90, 0, 0}});
	ofbx::MorphBake bake;
	ofbx::compileProgressiveMorph(*geometry, {track}, 0, 1, 256, bake);

	TASK_CHECK(bake.times.front() == 0 && bake.times.back() == 1);
	TASK_CHECK(hasTime(bake, 0.25) && hasTime(bake, 0.75));
	TASK_CHECK(bake.times.size() > 4);
	TASK_CHECK(strictlyIncreasing(bake.times));

	// constant before the first and after the last key
	TASK_CHECK(std::fabs(playWeight(bake, 0, 0.0) - 0.5) <= kWeightTol); // 20 / 40
	TASK_CHECK(std::fabs(playWeight(bake, 0, 1.0) - 1.0) <= kWeightTol); // clamped high
	const std::vector<RefChannel> reference = collectReference(*geometry, {track});
	TASK_CHECK(comparePlayback(bake, reference, baseFromScene(*geometry), 0, 1));
	return 0;
}

int caseDeformConstantNoTrack()
{
	// No track at all: every channel is its DeformPercent.
	GeoSpec geo = quadGeometry();
	ChannelSpec c0 = progressiveChannel();
	c0.deform = 50;
	ChannelSpec c1;
	c1.deform = 10;
	c1.weights = {40};
	ShapeSpec s;
	s.indices = {3};
	s.deltas = {0, 0, 1};
	c1.shapes.push_back(s);

	ScenePtr scene = loadText(buildFbx(geo, {c0, c1}));
	const ofbx::Geometry* geometry = scene->getGeometry(0);
	TASK_CHECK(geometry && geometry->getBlendShape());

	ofbx::MorphBake bake;
	ofbx::compileProgressiveMorph(*geometry, {}, 0.2, 0.8, 2, bake);
	TASK_CHECK(bake.times.size() == 2);
	TASK_CHECK(bake.times[0] == 0.2 && bake.times[1] == 0.8);
	TASK_CHECK(comparePlayback(bake, collectReference(*geometry, {}), baseFromScene(*geometry), 0.2, 0.8));
	return 0;
}

// ------------------------------------------------------------- cases: ownership

int caseOwnSourceLifetime()
{
	GeoSpec geo = quadGeometry();
	ChannelSpec c0 = progressiveChannel();
	ChannelSpec c1;
	c1.deform = 55;
	c1.weights = {40};
	ShapeSpec s;
	s.indices = {0};
	s.deltas = {2, 0, 0};
	c1.shapes.push_back(s);

	ScenePtr scene = loadText(buildFbx(geo, {c0, c1}));
	const ofbx::Geometry* geometry = scene->getGeometry(0);
	TASK_CHECK(geometry && geometry->getBlendShape());

	ofbx::MorphChannelTrack track;
	track.channel = 0;
	track.keys = makeKeys({{0, 5, 0, 300}, {0.4, 70, -100, 150}, {1, 40, 50, 0}});
	ofbx::MorphBake bake;
	ofbx::compileProgressiveMorph(*geometry, {track}, 0, 1, 256, bake);

	const std::vector<RefChannel> reference = collectReference(*geometry, {track});
	const std::vector<P3> base = baseFromScene(*geometry);
	const std::vector<double> probe = {0.0, 0.13, 0.4, 0.55, 0.77, 1.0};
	std::vector<std::vector<P3>> expected;
	for (double t : probe) expected.push_back(refPositions(reference, base, t));

	scene.reset(); // release the source scene

	TASK_CHECK(bake.base_positions.size() == 4);
	TASK_CHECK(bake.base_positions[3].z == 1);
	TASK_CHECK(bake.targets.size() == 4);
	for (const std::vector<ofbx::DVec3>& target : bake.targets) TASK_CHECK(target.size() == 4);
	// Shapes were copied densely, sparse entries only.
	TASK_CHECK(bake.targets[0][1].z == 2 && bake.targets[0][0].x == 0);
	TASK_CHECK(bake.targets[1][2].y == 4 && bake.targets[1][1].x == 0);
	TASK_CHECK(bake.targets[2][0].x == 5 && bake.targets[2][3].z == -3);
	TASK_CHECK(bake.targets[2][1].x == 0 && bake.targets[3][0].x == 2);
	TASK_CHECK(allFinite(bake.values) && allFinite(bake.in_tangent) && allFinite(bake.out_tangent));

	for (std::size_t p = 0; p < probe.size(); ++p)
	{
		const std::vector<P3> actual = playPositions(bake, probe[p]);
		for (std::size_t v = 0; v < actual.size(); ++v)
		{
			TASK_CHECK(std::fabs(actual[v].x - expected[p][v].x) <= 1e-8 * 16);
			TASK_CHECK(std::fabs(actual[v].y - expected[p][v].y) <= 1e-8 * 16);
			TASK_CHECK(std::fabs(actual[v].z - expected[p][v].z) <= 1e-8 * 16);
		}
	}
	return 0;
}

int caseOwnInterleavedCalls()
{
	GeoSpec geo = quadGeometry();
	ChannelSpec c0 = progressiveChannel();
	ScenePtr scene = loadText(buildFbx(geo, {c0}));
	const ofbx::Geometry* geometry = scene->getGeometry(0);
	TASK_CHECK(geometry && geometry->getBlendShape());

	ofbx::MorphChannelTrack trackA;
	trackA.channel = 0;
	trackA.keys = makeKeys({{0, 10, 0, 200}, {1, 90, 0, 0}});
	ofbx::MorphChannelTrack trackB;
	trackB.channel = 0;
	trackB.keys = makeKeys({{0, 80, 0, -100}, {1, 20, 0, 0}});

	ofbx::MorphBake first;
	ofbx::compileProgressiveMorph(*geometry, {trackA}, 0, 1, 128, first);
	const std::vector<double> savedTimes = first.times;
	const std::vector<double> savedValues = first.values;

	ofbx::MorphBake second;
	ofbx::compileProgressiveMorph(*geometry, {trackB}, 0.2, 0.8, 128, second);

	// The first output is untouched by the later call.
	TASK_CHECK(first.times == savedTimes);
	TASK_CHECK(first.values == savedValues);

	// Reusing the same output gives the same result as a fresh compile.
	ofbx::MorphBake again;
	ofbx::compileProgressiveMorph(*geometry, {trackA}, 0, 1, 128, again);
	TASK_CHECK(again.times == first.times);
	TASK_CHECK(again.values == first.values);
	TASK_CHECK(again.in_tangent == first.in_tangent);
	TASK_CHECK(again.out_tangent == first.out_tangent);
	TASK_CHECK(comparePlayback(second, collectReference(*geometry, {trackB}), baseFromScene(*geometry), 0.2, 0.8));
	return 0;
}

int caseOwnErrorsPreserveOutput()
{
	GeoSpec geo = quadGeometry();
	ChannelSpec c0 = progressiveChannel();
	ScenePtr scene = loadText(buildFbx(geo, {c0}));
	const ofbx::Geometry* geometry = scene->getGeometry(0);
	TASK_CHECK(geometry && geometry->getBlendShape());

	ofbx::MorphChannelTrack good;
	good.channel = 0;
	good.keys = makeKeys({{0, 10, 0, 100}, {1, 90, 0, 0}});

	{
		ofbx::MorphBake out = sentinelBake();
		TASK_CHECK(throwKind([&] { ofbx::compileProgressiveMorph(*geometry, {good}, 0, 1, 1, out); }) ==
		           ThrowKind::INVALID);
		TASK_CHECK(isSentinel(out));
	}
	{
		// A three-event curve with a two key budget.
		ofbx::MorphChannelTrack track;
		track.channel = 0;
		track.keys = makeKeys({{0, 32, 0, 66}, {1, 48, 66, 0}});
		ScenePtr narrow_scene = loadText(buildFbx(pointGeometry(), {singleShapeChannel(40)}));
		const ofbx::Geometry* narrow = narrow_scene->getGeometry(0);
		ofbx::MorphBake out = sentinelBake();
		TASK_CHECK(throwKind([&] { ofbx::compileProgressiveMorph(*narrow, {track}, 0, 1, 2, out); }) ==
		           ThrowKind::LENGTH);
		TASK_CHECK(isSentinel(out));
	}
	{
		ofbx::MorphBake out = sentinelBake();
		ofbx::MorphChannelTrack bad = good;
		bad.channel = 3;
		TASK_CHECK(throwKind([&] { ofbx::compileProgressiveMorph(*geometry, {bad}, 0, 1, 64, out); }) ==
		           ThrowKind::INVALID);
		TASK_CHECK(isSentinel(out));
	}
	{
		ofbx::MorphBake out = sentinelBake();
		TASK_CHECK(throwKind([&] { ofbx::compileProgressiveMorph(*geometry, {good, good}, 0, 1, 64, out); }) ==
		           ThrowKind::INVALID);
		TASK_CHECK(isSentinel(out));
	}
	{
		ofbx::MorphBake out = sentinelBake();
		ofbx::MorphChannelTrack bad = good;
		bad.keys.clear();
		TASK_CHECK(throwKind([&] { ofbx::compileProgressiveMorph(*geometry, {bad}, 0, 1, 64, out); }) ==
		           ThrowKind::INVALID);
		TASK_CHECK(isSentinel(out));
	}
	{
		ofbx::MorphBake out = sentinelBake();
		ofbx::MorphChannelTrack bad = good;
		bad.keys = makeKeys({{0.5, 10, 0, 0}, {0.5, 90, 0, 0}});
		TASK_CHECK(throwKind([&] { ofbx::compileProgressiveMorph(*geometry, {bad}, 0, 1, 64, out); }) ==
		           ThrowKind::INVALID);
		TASK_CHECK(isSentinel(out));
	}
	{
		ofbx::MorphBake out = sentinelBake();
		ofbx::MorphChannelTrack bad = good;
		bad.keys = makeKeys({{0, 10, 0, 0}, {1, std::numeric_limits<double>::quiet_NaN(), 0, 0}});
		TASK_CHECK(throwKind([&] { ofbx::compileProgressiveMorph(*geometry, {bad}, 0, 1, 64, out); }) ==
		           ThrowKind::INVALID);
		TASK_CHECK(isSentinel(out));
	}
	{
		ofbx::MorphBake out = sentinelBake();
		TASK_CHECK(throwKind([&] { ofbx::compileProgressiveMorph(*geometry, {good}, 1, 1, 64, out); }) ==
		           ThrowKind::INVALID);
		TASK_CHECK(isSentinel(out));
	}
	return 0;
}

int caseOwnInvalidGeometryData()
{
	// Shape index outside the control points.
	{
		ChannelSpec channel;
		channel.weights = {40};
		ShapeSpec s;
		s.indices = {4};
		s.deltas = {0, 0, 1};
		channel.shapes.push_back(s);
		ScenePtr scene = loadText(buildFbx(quadGeometry(), {channel}));
		const ofbx::Geometry* geometry = scene->getGeometry(0);
		TASK_CHECK(geometry && geometry->getBlendShape());
		ofbx::MorphBake out = sentinelBake();
		TASK_CHECK(throwKind([&] { ofbx::compileProgressiveMorph(*geometry, {}, 0, 1, 64, out); }) ==
		           ThrowKind::INVALID);
		TASK_CHECK(isSentinel(out));
	}
	// Duplicate sparse index.
	{
		ChannelSpec channel;
		channel.weights = {40};
		ShapeSpec s;
		s.indices = {1, 1};
		s.deltas = {0, 0, 1, 0, 0, 2};
		channel.shapes.push_back(s);
		ScenePtr scene = loadText(buildFbx(quadGeometry(), {channel}));
		const ofbx::Geometry* geometry = scene->getGeometry(0);
		ofbx::MorphBake out = sentinelBake();
		TASK_CHECK(throwKind([&] { ofbx::compileProgressiveMorph(*geometry, {}, 0, 1, 64, out); }) ==
		           ThrowKind::INVALID);
		TASK_CHECK(isSentinel(out));
	}
	// Vertex and index count mismatch.
	{
		ChannelSpec channel;
		channel.weights = {40};
		ShapeSpec s;
		s.indices = {1, 2};
		s.deltas = {0, 0, 1};
		channel.shapes.push_back(s);
		ScenePtr scene = loadText(buildFbx(quadGeometry(), {channel}));
		const ofbx::Geometry* geometry = scene->getGeometry(0);
		ofbx::MorphBake out = sentinelBake();
		TASK_CHECK(throwKind([&] { ofbx::compileProgressiveMorph(*geometry, {}, 0, 1, 64, out); }) ==
		           ThrowKind::INVALID);
		TASK_CHECK(isSentinel(out));
	}
	// FullWeights count mismatch.
	{
		ChannelSpec channel;
		channel.weights = {20, 40};
		ShapeSpec s;
		s.indices = {1};
		s.deltas = {0, 0, 1};
		channel.shapes.push_back(s);
		ScenePtr scene = loadText(buildFbx(quadGeometry(), {channel}));
		const ofbx::Geometry* geometry = scene->getGeometry(0);
		ofbx::MorphBake out = sentinelBake();
		TASK_CHECK(throwKind([&] { ofbx::compileProgressiveMorph(*geometry, {}, 0, 1, 64, out); }) ==
		           ThrowKind::INVALID);
		TASK_CHECK(isSentinel(out));
	}
	// Decreasing thresholds.
	{
		ChannelSpec channel;
		channel.weights = {60, 20};
		for (int i = 0; i < 2; ++i)
		{
			ShapeSpec s;
			s.indices = {i + 1};
			s.deltas = {0, 0, 1};
			channel.shapes.push_back(s);
		}
		ScenePtr scene = loadText(buildFbx(quadGeometry(), {channel}));
		const ofbx::Geometry* geometry = scene->getGeometry(0);
		ofbx::MorphBake out = sentinelBake();
		TASK_CHECK(throwKind([&] { ofbx::compileProgressiveMorph(*geometry, {}, 0, 1, 64, out); }) ==
		           ThrowKind::INVALID);
		TASK_CHECK(isSentinel(out));
	}
	return 0;
}

int caseOwnEmptyAndNoBlendShape()
{
	// Geometry without a blend shape is legal and yields an empty deformation.
	{
		ScenePtr scene = loadText(buildFbx(quadGeometry(), {}));
		const ofbx::Geometry* geometry = scene->getGeometry(0);
		TASK_CHECK(geometry != nullptr);
		TASK_CHECK(geometry->getBlendShape() == nullptr);
		ofbx::MorphBake bake;
		ofbx::compileProgressiveMorph(*geometry, {}, 0, 5, 2, bake);
		TASK_CHECK(bake.base_positions.size() == 4);
		TASK_CHECK(bake.base_positions[1].x == 1);
		TASK_CHECK(bake.targets.empty());
		TASK_CHECK(bake.values.empty());
		TASK_CHECK(bake.in_tangent.empty());
		TASK_CHECK(bake.out_tangent.empty());
		TASK_CHECK(bake.times.size() == 2 && bake.times[0] == 0 && bake.times[1] == 5);

		ofbx::MorphChannelTrack track;
		track.channel = 0;
		track.keys = makeKeys({{0, 10, 0, 0}, {1, 20, 0, 0}});
		ofbx::MorphBake out = sentinelBake();
		TASK_CHECK(throwKind([&] { ofbx::compileProgressiveMorph(*geometry, {track}, 0, 1, 8, out); }) ==
		           ThrowKind::INVALID);
		TASK_CHECK(isSentinel(out));
	}
	// Empty geometry with no control points at all.
	{
		GeoSpec empty;
		ScenePtr scene = loadText(buildFbx(empty, {}));
		const ofbx::Geometry* geometry = scene->getGeometry(0);
		TASK_CHECK(geometry != nullptr);
		ofbx::MorphBake bake;
		ofbx::compileProgressiveMorph(*geometry, {}, 0, 1, 2, bake);
		TASK_CHECK(bake.base_positions.empty());
		TASK_CHECK(bake.targets.empty());
		TASK_CHECK(bake.times.size() == 2);
	}
	return 0;
}

int caseOwnThresholdQuery()
{
	// FullWeights are exposed exactly as loaded and in file order; a channel
	// without FullWeights reports an empty array and a null pointer.
	GeoSpec geo = quadGeometry();
	ChannelSpec c0 = progressiveChannel();
	ChannelSpec c1;
	c1.weights = {40, 80};
	c1.write_weights = false;
	for (int i = 0; i < 2; ++i)
	{
		ShapeSpec s;
		s.indices = {i + 1};
		s.deltas = {0, 0, 1};
		c1.shapes.push_back(s);
	}
	ScenePtr scene = loadText(buildFbx(geo, {c0, c1}));
	const ofbx::Geometry* geometry = scene->getGeometry(0);
	const ofbx::BlendShape* blend = geometry->getBlendShape();
	TASK_CHECK(blend != nullptr);
	TASK_CHECK(blend->getBlendShapeChannelCount() == 2);

	const ofbx::BlendShapeChannel* first = blend->getBlendShapeChannel(0);
	TASK_CHECK(first->getFullWeightsCount() == 3);
	TASK_CHECK(first->getFullWeights() != nullptr);
	TASK_CHECK(first->getFullWeights()[0] == 25);
	TASK_CHECK(first->getFullWeights()[1] == 60);
	TASK_CHECK(first->getFullWeights()[2] == 100);

	const ofbx::BlendShapeChannel* second = blend->getBlendShapeChannel(1);
	TASK_CHECK(second->getFullWeightsCount() == 0);
	TASK_CHECK(second->getFullWeights() == nullptr);
	return 0;
}

} // namespace

extern const struct task_case task_cases[];
extern const size_t task_case_count;

const struct task_case task_cases[] = {
    {"events", "three_crossings", caseEventThreeCrossings},
    {"events", "tangency", caseEventTangency},
    {"events", "plateau", caseEventPlateau},
    {"events", "interleaved", caseEventInterleaved},
    {"events", "coincident_channels", caseEventCoincidentChannels},
    {"events", "clipped", caseEventClipped},
    {"deformation", "two_channels_sparse", caseDeformTwoChannels},
    {"deformation", "corner_versus_control", caseDeformCornerVersusControl},
    {"deformation", "outside_domain", caseDeformOutsideDomain},
    {"deformation", "constant_no_track", caseDeformConstantNoTrack},
    {"ownership", "source_lifetime", caseOwnSourceLifetime},
    {"ownership", "interleaved_calls", caseOwnInterleavedCalls},
    {"ownership", "errors_preserve_output", caseOwnErrorsPreserveOutput},
    {"ownership", "invalid_geometry_data", caseOwnInvalidGeometryData},
    {"ownership", "empty_and_no_blend_shape", caseOwnEmptyAndNoBlendShape},
    {"ownership", "threshold_query", caseOwnThresholdQuery},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
