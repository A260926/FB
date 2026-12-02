// SPDX-License-Identifier: Apache-2.0
// ----------------------------------------------------------------------------
// Copyright 2026 Arm Limited
//
// Licensed under the Apache License, Version 2.0 (the "License"); you may not
// use this file except in compliance with the License. You may obtain a copy
// of the License at:
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS, WITHOUT
// WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied. See the
// License for the specific language governing permissions and limitations
// under the License.
// ----------------------------------------------------------------------------

#if !defined(ASTCENC_DECOMPRESS_ONLY)

/**
 * @brief Normal-aware LDR candidate selection metric.
 *
 * The fast channel-space metric used to order the block mode search is a weighted sum of squared
 * component differences. It is a useful search ordering hint, but it is not a lower bound for the
 * visual error of a compressed tangent-space normal: low component MSE does not guarantee that the
 * decoded normals shade similarly under a moving, low-angle light.
 *
 * The metric in this file scores every retained candidate through the same decode the hardware
 * performs - endpoint unquantization, weight unquantization and interpolation - then rebuilds the
 * positive-hemisphere unit normal from the two stored components. Both the source texel and the
 * decoded texel use the same rules, so the comparison is between two reconstructed normals rather
 * than between two coordinate encodings.
 */

#include "astcenc_internal.h"

#include <assert.h>

/**
 * @brief Fixed light directions used by the Lambert term of the normal-aware LDR metric.
 *
 * The first light is overhead; the others are grazing angles where small angular errors produce
 * the largest shading changes. All directions are unit length and live in the positive hemisphere.
 * The table is part of the metric contract, so it must not be tuned per image or per block.
 */
const float normal_ldr_light_dirs[NORMAL_LDR_LIGHT_COUNT][3] {
	{  0.0000000f,  0.0000000f, 1.0000000f },  // Overhead
	{  0.8164966f,  0.0000000f, 0.5773503f },  // Grazing along +X
	{  0.0000000f,  0.8164966f, 0.5773503f },  // Grazing along +Y
	{ -0.5773503f, -0.5773503f, 0.5773503f }   // Diagonal grazing
};

/**
 * @brief Test if the normal-aware LDR metric is active for a configuration.
 *
 * @param config   The compressor configuration.
 *
 * @return @c true if candidates must be selected with the normal-aware metric.
 */
bool normal_ldr_metric_enabled(
	const astcenc_config& config
) {
	return (config.flags & ASTCENC_FLG_NORMAL_LDR_METRIC) != 0;
}

/**
 * @brief Map two UNORM16 color components onto signed normal coordinates.
 *
 * The normal map swizzle stores the two normal components in the red and alpha channels, so the
 * input arguments are those two channels. The mapping is the standard UNORM decode followed by
 * the @c 2*v - 1 remap to the signed [-1, 1] range.
 *
 * @param      red     The red color component in the 0-65535 UNORM16 range.
 * @param      alpha   The alpha color component in the 0-65535 UNORM16 range.
 * @param[out] x       The signed X normal component.
 * @param[out] y       The signed Y normal component.
 */
static inline void normal_ldr_decode_components(
	float red,
	float alpha,
	float& x,
	float& y
) {
	x = (red * (2.0f / 65535.0f)) - 1.0f;
	y = (alpha * (2.0f / 65535.0f)) - 1.0f;
}

/**
 * @brief Project XY onto the unit circle when needed and complete the positive-hemisphere normal.
 *
 * If the reconstructed XY point falls outside the unit circle it is radially projected back onto
 * the circle; the same rule is applied to source and decoded texels. The Z component is always the
 * non-negative square root, forcing the result onto the positive hemisphere.
 *
 * @param      x   The signed X normal component, replaced by the projected value.
 * @param      y   The signed Y normal component, replaced by the projected value.
 * @param[out] n   The resulting unit normal as (X, Y, Z).
 */
static inline void normal_ldr_reconstruct(
	float x,
	float y,
	float n[3]
) {
	float radius_sq = (x * x) + (y * y);
	if (radius_sq > 1.0f)
	{
		float scale = 1.0f / astc::sqrt(radius_sq);
		x *= scale;
		y *= scale;
		radius_sq = 1.0f;
	}

	n[0] = x;
	n[1] = y;
	n[2] = astc::sqrt(1.0f - radius_sq);
}

/**
 * @brief Score one texel against the source normal using the normal-aware metric.
 *
 * @param src_x   The source signed X component.
 * @param src_y   The source signed Y component.
 * @param dec_x   The decoded signed X component.
 * @param dec_y   The decoded signed Y component.
 *
 * @return The combined angular and Lambert cost for the texel.
 */
static float normal_ldr_texel_cost(
	float src_x,
	float src_y,
	float dec_x,
	float dec_y
) {
	float src_n[3];
	float dec_n[3];
	normal_ldr_reconstruct(src_x, src_y, src_n);
	normal_ldr_reconstruct(dec_x, dec_y, dec_n);

	float dot = (src_n[0] * dec_n[0]) + (src_n[1] * dec_n[1]) + (src_n[2] * dec_n[2]);
	dot = astc::clamp(dot, -1.0f, 1.0f);
	float angular_cost = 1.0f - dot;

	float lambert_cost = 0.0f;
	for (unsigned int i = 0; i < NORMAL_LDR_LIGHT_COUNT; i++)
	{
		const float* light = normal_ldr_light_dirs[i];

		float src_dot = (src_n[0] * light[0]) + (src_n[1] * light[1]) + (src_n[2] * light[2]);
		float dec_dot = (dec_n[0] * light[0]) + (dec_n[1] * light[1]) + (dec_n[2] * light[2]);

		// Two-sided Lambert response clamps negative dot products to black
		float src_l = astc::max(0.0f, src_dot);
		float dec_l = astc::max(0.0f, dec_dot);

		float intensity_diff = src_l - dec_l;
		lambert_cost += intensity_diff * intensity_diff;
	}

	return (NORMAL_LDR_DIRECTION_WEIGHT * angular_cost)
	     + (NORMAL_LDR_LAMBERT_WEIGHT * lambert_cost);
}

/* See header for documentation. */
float compute_symbolic_block_normal_ldr_error(
	const astcenc_config& config,
	const block_size_descriptor& bsd,
	const symbolic_compressed_block& scb,
	const image_block& blk
) {
	assert(config.flags & ASTCENC_FLG_MAP_NORMAL);
	assert(config.profile == ASTCENC_PRF_LDR || config.profile == ASTCENC_PRF_LDR_SRGB);

	// Error blocks cannot be decoded into normals and must never win selection
	if (scb.block_type == SYM_BTYPE_ERROR)
	{
		return ERROR_CALC_DEFAULT;
	}

	// Decode through the real decode path: endpoint unquantization, weight unquantization and
	// interpolation all run exactly as they would when the block is decoded in an application.
	image_block decoded {};
	decoded.texel_count = bsd.texel_count;
	decoded.decode_unorm8 = blk.decode_unorm8;

	bool is_valid = decompress_symbolic_block(
	    config.profile, bsd, blk.pos_x, blk.pos_y, blk.pos_z, scb, decoded);

	if (!is_valid)
	{
		return ERROR_CALC_DEFAULT;
	}

	// Edge blocks pad the footprint with edge-clamped duplicate texels. Only texels inside the
	// source image contribute; the first active_count entries are the real ones in raster order.
	unsigned int active_count = blk.normal_active_count;
	if ((active_count == 0) || (active_count > bsd.texel_count))
	{
		active_count = bsd.texel_count;
	}

	float total_cost = 0.0f;
	for (unsigned int i = 0; i < active_count; i++)
	{
		float src_x;
		float src_y;
		float dec_x;
		float dec_y;

		// The symbolic decoder emits normalized [0,1] floats; the encoder image block works in
		// the 0-65535 UNORM16 space, so bring the decoded channels back to that scale before the
		// shared signed remap. The -normal swizzle stores normal X in red and normal Y in alpha.
		normal_ldr_decode_components(blk.data_r[i], blk.data_a[i], src_x, src_y);
		normal_ldr_decode_components(
		    decoded.data_r[i] * 65535.0f, decoded.data_a[i] * 65535.0f, dec_x, dec_y);

		total_cost += normal_ldr_texel_cost(src_x, src_y, dec_x, dec_y);
	}

	return total_cost;
}

/* See header for documentation. */
void normal_ldr_retain_candidate(
	const astcenc_config& config,
	const block_size_descriptor& bsd,
	const image_block& blk,
	const symbolic_compressed_block& workscb,
	symbolic_compressed_block& scb
) {
	float normal_error = compute_symbolic_block_normal_ldr_error(config, bsd, workscb, blk);

	// The fast metric never participates in this comparison, so a candidate cannot be discarded
	// because its search-ordering score looked weak before its decoded normal cost was known.
	if (normal_error < scb.errorval)
	{
		scb = workscb;
		scb.errorval = normal_error;
	}
}

#endif
