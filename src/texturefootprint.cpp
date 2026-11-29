// This file is part of meshoptimizer library; see meshoptimizer.h for version/license details
#include "texturefootprint.h"

#include "meshoptimizer.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace meshopt
{

// A cell intersection with area below this threshold is considered a zero-area contact (shared edge or corner).
// The threshold is far above double precision noise for coordinates bounded by the contract (|uv| <= 1e6 after
// translating into cell-local space, per-axis extent <= 8) and far below the smallest legitimate sliver.
static const double kTextureFootprintAreaEpsilon = 1e-12;

struct UVPoint
{
	double v[2];
};

static size_t clipPolygonHalf(UVPoint* output, const UVPoint* input, size_t count, int axis, double bound, bool positive)
{
	size_t result = 0;

	for (size_t i = 0; i < count; ++i)
	{
		const UVPoint& a = input[i];
		const UVPoint& b = input[(i + 1) % count];

		double da = positive ? a.v[axis] - bound : bound - a.v[axis];
		double db = positive ? b.v[axis] - bound : bound - b.v[axis];

		if (da >= 0)
			output[result++] = a;

		if ((da >= 0) != (db >= 0))
		{
			double t = da / (da - db);

			UVPoint p;
			p.v[0] = a.v[0] + (b.v[0] - a.v[0]) * t;
			p.v[1] = a.v[1] + (b.v[1] - a.v[1]) * t;
			p.v[axis] = bound; // keep the boundary coordinate exact

			output[result++] = p;
		}
	}

	return result;
}

static double polygonArea(const UVPoint* poly, size_t count)
{
	double sum = 0;

	for (size_t i = 0; i < count; ++i)
	{
		const UVPoint& a = poly[i];
		const UVPoint& b = poly[(i + 1) % count];

		sum += a.v[0] * b.v[1] - b.v[0] * a.v[1];
	}

	return fabs(sum) * 0.5;
}

static bool validateUV(const float* triangle_uv)
{
	double minv[2] = {double(triangle_uv[0]), double(triangle_uv[1])};
	double maxv[2] = {minv[0], minv[1]};

	for (size_t i = 0; i < 3; ++i)
	{
		for (size_t k = 0; k < 2; ++k)
		{
			float f = triangle_uv[i * 2 + k];

			if (!isfinite(f) || fabsf(f) > 1e6f)
				return false;

			double d = double(f);

			if (d < minv[k])
				minv[k] = d;
			if (d > maxv[k])
				maxv[k] = d;
		}
	}

	// per-axis extent is limited to allow a bounded candidate cell search
	return maxv[0] - minv[0] <= 8.0 && maxv[1] - minv[1] <= 8.0;
}

static int compareUint64(const void* lhs, const void* rhs)
{
	uint64_t a = *static_cast<const uint64_t*>(lhs);
	uint64_t b = *static_cast<const uint64_t*>(rhs);

	return a < b ? -1 : (a > b ? 1 : 0);
}

size_t computeTextureFootprint(uint64_t* tiles, size_t capacity, const float* triangle_uv, unsigned int texture, unsigned int columns, unsigned int rows)
{
	if (triangle_uv == NULL)
		return SIZE_MAX;

	if (columns < 1 || columns > 16 || rows < 1 || rows > 16)
		return SIZE_MAX;

	if (!validateUV(triangle_uv))
		return SIZE_MAX;

	double u[3], v[3];
	double minu = 1e30, maxu = -1e30, minv = 1e30, maxv = -1e30;

	for (size_t i = 0; i < 3; ++i)
	{
		u[i] = double(triangle_uv[i * 2 + 0]);
		v[i] = double(triangle_uv[i * 2 + 1]);

		minu = u[i] < minu ? u[i] : minu;
		maxu = u[i] > maxu ? u[i] : maxu;
		minv = v[i] < minv ? v[i] : minv;
		maxv = v[i] > maxv ? v[i] : maxv;
	}

	// signed area of the unwrapped triangle; a degenerate triangle has an empty footprint
	double area2 = (u[1] - u[0]) * (v[2] - v[0]) - (u[2] - u[0]) * (v[1] - v[0]);

	uint64_t keys[kTextureFootprintMaxTiles];
	size_t key_count = 0;

	if (area2 != 0)
	{
		long long xmin = (long long)floor(minu), xmax = (long long)floor(maxu);
		long long ymin = (long long)floor(minv), ymax = (long long)floor(maxv);

		// the per-axis extent limit guarantees at most 9 candidate cells per axis
		for (long long y = ymin; y <= ymax; ++y)
		{
			for (long long x = xmin; x <= xmax; ++x)
			{
				// work in cell-local coordinates for numerical robustness; x/y are exact integers
				UVPoint poly[16], temp[16];

				for (size_t i = 0; i < 3; ++i)
				{
					poly[i].v[0] = u[i] - double(x);
					poly[i].v[1] = v[i] - double(y);
				}

				size_t count = 3;
				count = clipPolygonHalf(temp, poly, count, 0, 0.0, true);
				count = clipPolygonHalf(poly, temp, count, 0, 1.0, false);
				count = clipPolygonHalf(temp, poly, count, 1, 0.0, true);
				count = clipPolygonHalf(poly, temp, count, 1, 1.0, false);

				if (count < 3 || polygonArea(poly, count) <= kTextureFootprintAreaEpsilon)
					continue;

				// wrap the unbounded lattice coordinates into the repeating texture grid
				unsigned int tx = unsigned((x % (long long)columns + (long long)columns) % (long long)columns);
				unsigned int ty = unsigned((y % (long long)rows + (long long)rows) % (long long)rows);

				uint64_t key = (uint64_t(texture) << 8) | (uint64_t(ty) << 4) | uint64_t(tx);
				assert(key_count < kTextureFootprintMaxTiles);
				keys[key_count++] = key;
			}
		}

		qsort(keys, key_count, sizeof(keys[0]), compareUint64);

		size_t unique = 0;
		for (size_t i = 0; i < key_count; ++i)
			if (unique == 0 || keys[i] != keys[unique - 1])
				keys[unique++] = keys[i];

		key_count = unique;
	}

	if (key_count > capacity)
		return SIZE_MAX;
	if (key_count && tiles == NULL)
		return SIZE_MAX;

	for (size_t i = 0; i < key_count; ++i)
		tiles[i] = keys[i];

	return key_count;
}

} // namespace meshopt

size_t meshopt_computeTextureFootprint(struct meshopt_TextureTile* tiles, size_t tile_capacity, const float* triangle_uv, unsigned int texture, const struct meshopt_TextureGrid* grids, size_t grid_count)
{
	using namespace meshopt;

	if (grid_count == 0 || grids == NULL || texture >= grid_count)
		return SIZE_MAX;

	for (size_t i = 0; i < grid_count; ++i)
		if (grids[i].columns < 1 || grids[i].columns > 16 || grids[i].rows < 1 || grids[i].rows > 16)
			return SIZE_MAX;

	uint64_t keys[kTextureFootprintMaxTiles];
	size_t key_count = computeTextureFootprint(keys, sizeof(keys) / sizeof(keys[0]), triangle_uv, texture, grids[texture].columns, grids[texture].rows);

	if (key_count == SIZE_MAX)
		return SIZE_MAX;

	if (key_count > tile_capacity || (key_count && tiles == NULL))
		return SIZE_MAX;

	for (size_t i = 0; i < key_count; ++i)
	{
		tiles[i].texture = unsigned(keys[i] >> 8);
		tiles[i].y = unsigned((keys[i] >> 4) & 15);
		tiles[i].x = unsigned(keys[i] & 15);
	}

	return key_count;
}
