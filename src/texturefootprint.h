// This file is part of meshoptimizer library; see meshoptimizer.h for version/license details
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace meshopt
{

// Maximum number of tiles a single triangle can cover; a UV triangle has per-axis extent <= 8, so it can
// intersect at most 9x9 unit cells before wrapping is applied.
const size_t kTextureFootprintMaxTiles = 128;

// Computes the set of texture tiles covered by a UV triangle with positive intersection area.
// The triangle is intersected with the infinitely repeating grid in unwrapped space; each covered cell is then
// wrapped modulo columns/rows and deduplicated. Results are packed as (texture << 8) | (y << 4) | x, sorted in
// ascending key order which matches the (texture, y, x) order; this packing requires columns/rows to be <= 16.
// Returns the number of tiles written, or SIZE_MAX if the input is invalid or the capacity is insufficient (in
// which case tiles is not modified).
size_t computeTextureFootprint(uint64_t* tiles, size_t capacity, const float* triangle_uv, unsigned int texture, unsigned int columns, unsigned int rows);

} // namespace meshopt
