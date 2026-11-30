// Load the bundled progressive blend shape fixture, compile it into the flat
// morph representation, rebuild one frame and write it as an OBJ file.
#include "fixture.h"
#include "ofbx_morph.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <vector>

namespace {

double hermite(double p0, double m0, double p1, double m1, double dt, double s)
{
	const double s2 = s * s;
	const double s3 = s2 * s;
	return (2 * s3 - 3 * s2 + 1) * p0 + (s3 - 2 * s2 + s) * dt * m0 +
	       (-2 * s3 + 3 * s2) * p1 + (s3 - s2) * dt * m1;
}

double sampleTarget(const ofbx::MorphBake& bake, std::size_t target, double time)
{
	const std::size_t count = bake.targets.size();
	if (time <= bake.times.front()) return bake.values[target];
	if (time >= bake.times.back()) return bake.values[(bake.times.size() - 1) * count + target];
	std::size_t i = 0;
	while (i + 2 < bake.times.size() && bake.times[i + 1] <= time) ++i;
	const double dt = bake.times[i + 1] - bake.times[i];
	return hermite(bake.values[i * count + target], bake.out_tangent[i * count + target],
	               bake.values[(i + 1) * count + target], bake.in_tangent[(i + 1) * count + target],
	               dt, (time - bake.times[i]) / dt);
}

} // namespace

int main(int argc, char** argv)
{
	if (argc < 2)
	{
		std::fprintf(stderr, "usage: %s <out.obj>\n", argv[0]);
		return 2;
	}

	ofbx::IScene* scene = load_fixture();
	if (!scene) return 3;
	const ofbx::Geometry* geometry = scene->getGeometry(0);
	if (!geometry) return 4;
	const ofbx::BlendShape* blend = geometry->getBlendShape();
	if (!blend || blend->getBlendShapeChannelCount() < 1) return 5;

	ofbx::MorphChannelTrack track;
	track.channel = 0;
	track.keys = {{0.0, 0.0, 0.0, 0.0}, {1.0, 100.0, 0.0, 0.0}};
	const double frame_time = 0.75;

	ofbx::MorphBake bake;
	ofbx::compileProgressiveMorph(*geometry, {track}, 0.0, 1.0, 64, bake);
	if (bake.base_positions.empty() || bake.targets.empty()) return 6;

	std::vector<ofbx::DVec3> positions = bake.base_positions;
	const std::size_t count = bake.targets.size();
	for (std::size_t target = 0; target < count; ++target)
	{
		const double w = sampleTarget(bake, target, frame_time);
		const std::vector<ofbx::DVec3>& delta = bake.targets[target];
		for (std::size_t v = 0; v < positions.size(); ++v)
		{
			positions[v].x += w * delta[v].x;
			positions[v].y += w * delta[v].y;
			positions[v].z += w * delta[v].z;
		}
	}

	const ofbx::GeometryData& data = geometry->getGeometryData();
	const ofbx::Vec3Attributes corner_positions = data.getPositions();

	std::ofstream out(argv[1]);
	if (!out) return 7;
	out.precision(9);
	for (const ofbx::DVec3& p : positions)
		out << "v " << p.x << ' ' << p.y << ' ' << p.z << '\n';

	int faces = 0;
	for (int pi = 0; pi < data.getPartitionCount(); ++pi)
	{
		const ofbx::GeometryPartition part = data.getPartition(pi);
		for (int poly = 0; poly < part.polygon_count; ++poly)
		{
			const ofbx::GeometryPartition::Polygon& polygon = part.polygons[poly];
			// triangulate() writes the resulting corner indices into the caller's
			// buffer; a convex n-gon yields n - 2 triangles.
			std::vector<int> indices((std::size_t)std::max(3 * (polygon.vertex_count - 2), 3));
			const int tris = (int)ofbx::triangulate(data, polygon, indices.data());
			for (int t = 0; t + 2 < tris; t += 3)
			{
				out << "f";
				for (int k = 0; k < 3; ++k)
				{
					const int corner = indices[(std::size_t)(t + k)];
					const int control = corner_positions.indices ? corner_positions.indices[corner] : corner;
					out << ' ' << (control + 1);
				}
				out << '\n';
				++faces;
			}
		}
	}
	out.flush();
	const bool ok = out.good() && faces > 0;
	out.close();
	scene->destroy();
	if (!ok) return 8;

	std::printf("PROGRESSIVE_EXAMPLE time=%.3f vertices=%zu faces=%d targets=%zu keys=%zu\n",
	            frame_time, positions.size(), faces, bake.targets.size(), bake.times.size());
	return 0;
}
