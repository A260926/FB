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

// Standalone checker for the normal-aware LDR candidate selection mode.
//
// This tool never looks at the encoder's candidate ranking. It takes the
// original normal texture and a produced .astc file, decodes every physical
// block through the public symbolic decode path, rebuilds the source and
// decoded normals with the same projection rule, and prints angular and
// fixed-light Lambert shading errors. The library normal-aware cost is then
// recomputed locally and cross-checked against the codec implementation.

#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <vector>

#include "astcenc.h"
#include "astcenc_internal.h"

namespace
{

constexpr float PI = 3.14159265358979323846f;

struct RawImage
{
	unsigned int dim_x;
	unsigned int dim_y;
	std::vector<uint8_t> rgba;
};

/**
 * @brief Read the minimal uncompressed 32-bit BGRA TGA written by the test generator.
 */
bool load_tga(const char* path, RawImage& image)
{
	std::ifstream file(path, std::ios::binary);
	if (!file)
	{
		std::fprintf(stderr, "ERROR: cannot open %s\n", path);
		return false;
	}

	uint8_t header[18];
	file.read(reinterpret_cast<char*>(header), sizeof(header));
	if (!file || header[2] != 2 || header[16] != 32)
	{
		std::fprintf(stderr, "ERROR: %s is not an uncompressed 32-bit TGA\n", path);
		return false;
	}

	image.dim_x = static_cast<unsigned int>(header[12] | (header[13] << 8));
	image.dim_y = static_cast<unsigned int>(header[14] | (header[15] << 8));
	bool top_to_bottom = (header[17] & 0x20) != 0;

	image.rgba.resize(static_cast<size_t>(image.dim_x) * image.dim_y * 4);
	file.read(reinterpret_cast<char*>(image.rgba.data()),
	          static_cast<std::streamsize>(image.rgba.size()));
	if (!file)
	{
		std::fprintf(stderr, "ERROR: short pixel data in %s\n", path);
		return false;
	}

	if (!top_to_bottom)
	{
		size_t row_bytes = static_cast<size_t>(image.dim_x) * 4;
		std::vector<uint8_t> temp(row_bytes);
		for (unsigned int y = 0; y < image.dim_y / 2; y++)
		{
			uint8_t* a = image.rgba.data() + (y * row_bytes);
			uint8_t* b = image.rgba.data() + ((image.dim_y - 1 - y) * row_bytes);
			std::memcpy(temp.data(), a, row_bytes);
			std::memcpy(a, b, row_bytes);
			std::memcpy(b, temp.data(), row_bytes);
		}
	}

	return true;
}

/**
 * @brief Read an ASTC container header and the 16-byte blocks that follow.
 */
bool load_astc(const char* path, unsigned int block[3], unsigned int dim[3],
               std::vector<uint8_t>& blocks)
{
	std::ifstream file(path, std::ios::binary);
	if (!file)
	{
		std::fprintf(stderr, "ERROR: cannot open %s\n", path);
		return false;
	}

	uint8_t header[16];
	file.read(reinterpret_cast<char*>(header), sizeof(header));
	if (!file)
	{
		std::fprintf(stderr, "ERROR: short ASTC header in %s\n", path);
		return false;
	}

	unsigned int magic = header[0] | (header[1] << 8) | (header[2] << 16) |
	                     (static_cast<unsigned int>(header[3]) << 24);
	if (magic != 0x5CA1AB13u)
	{
		std::fprintf(stderr, "ERROR: bad ASTC magic in %s\n", path);
		return false;
	}

	block[0] = header[4];
	block[1] = header[5];
	block[2] = header[6];
	dim[0] = header[7] | (header[8] << 8) | (header[9] << 16);
	dim[1] = header[10] | (header[11] << 8) | (header[12] << 16);
	dim[2] = header[13] | (header[14] << 8) | (header[15] << 16);

	file.seekg(0, std::ios::end);
	std::streamoff size = file.tellg() - static_cast<std::streamoff>(sizeof(header));
	if ((size <= 0) || ((size % 16) != 0))
	{
		std::fprintf(stderr, "ERROR: ASTC payload size is invalid in %s\n", path);
		return false;
	}

	blocks.resize(static_cast<size_t>(size));
	file.seekg(sizeof(header), std::ios::beg);
	file.read(reinterpret_cast<char*>(blocks.data()), size);
	return static_cast<bool>(file);
}

inline float signed_unorm16(float value)
{
	return (value * (2.0f / 65535.0f)) - 1.0f;
}

/**
 * @brief Reconstruct a positive-hemisphere unit normal, projecting XY onto the circle if needed.
 */
void reconstruct(float x, float y, float n[3], bool& was_outside_circle)
{
	float radius_sq = (x * x) + (y * y);
	was_outside_circle = radius_sq > 1.0f;
	if (was_outside_circle)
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
 * @brief Local copy of the published metric, kept independent of the codec scoring call sites.
 */
float local_texel_cost(const float src[3], const float dec[3])
{
	float dot = (src[0] * dec[0]) + (src[1] * dec[1]) + (src[2] * dec[2]);
	dot = astc::clamp(dot, -1.0f, 1.0f);
	float angular = 1.0f - dot;

	float lambert = 0.0f;
	for (unsigned int i = 0; i < NORMAL_LDR_LIGHT_COUNT; i++)
	{
		const float* light = normal_ldr_light_dirs[i];
		float src_dot = (src[0] * light[0]) + (src[1] * light[1]) + (src[2] * light[2]);
		float dec_dot = (dec[0] * light[0]) + (dec[1] * light[1]) + (dec[2] * light[2]);
		float diff = astc::max(0.0f, src_dot) - astc::max(0.0f, dec_dot);
		lambert += diff * diff;
	}

	return (NORMAL_LDR_DIRECTION_WEIGHT * angular) + (NORMAL_LDR_LAMBERT_WEIGHT * lambert);
}

} // namespace

int main(int argc, char** argv)
{
	if (argc != 3)
	{
		std::fprintf(stderr, "usage: %s <input.tga> <compressed.astc>\n", argv[0]);
		return 2;
	}

	RawImage source;
	if (!load_tga(argv[1], source))
	{
		return 1;
	}

	unsigned int block[3];
	unsigned int dim[3];
	std::vector<uint8_t> blocks;
	if (!load_astc(argv[2], block, dim, blocks))
	{
		return 1;
	}

	if ((dim[0] != source.dim_x) || (dim[1] != source.dim_y) || (dim[2] != 1))
	{
		std::fprintf(stderr, "ERROR: TGA %ux%u and ASTC %ux%ux%u dimensions differ\n",
		             source.dim_x, source.dim_y, dim[0], dim[1], dim[2]);
		return 1;
	}

	prepare_angular_tables();

	// block_size_descriptor is ~15 MB of tables, so it must live on the heap (the unit tests do
	// the same) rather than the main-thread stack. Keep every legal block mode: pass 3 of the
	// descriptor construction only runs when modes cannot be omitted, and decoding a bitstream
	// produced by the full encoder needs those otherwise-unused modes.
	auto bsd_storage = std::make_unique<block_size_descriptor>();
	block_size_descriptor& bsd = *bsd_storage;
	init_block_size_descriptor(block[0], block[1], block[2], false, 4, 1.0f, bsd);

	astcenc_config config {};
	astcenc_error status = astcenc_config_init(
	    ASTCENC_PRF_LDR, block[0], block[1], block[2], ASTCENC_PRE_MEDIUM,
	    ASTCENC_FLG_MAP_NORMAL | ASTCENC_FLG_NORMAL_LDR_METRIC, &config);
	if (status != ASTCENC_SUCCESS)
	{
		std::fprintf(stderr, "ERROR: config init failed: %s\n", astcenc_get_error_string(status));
		return 1;
	}

	unsigned int blocks_x = (dim[0] + block[0] - 1) / block[0];
	unsigned int blocks_y = (dim[1] + block[1] - 1) / block[1];

	std::printf("normal_ldr_check\n");
	std::printf("  image:        %ux%u, block: %ux%u, block count: %u\n",
	            dim[0], dim[1], block[0], block[1], blocks_x * blocks_y);
	std::printf("  lights:       %u fixed directions, angular weight %.2f, Lambert weight %.2f\n",
	            NORMAL_LDR_LIGHT_COUNT,
	            static_cast<double>(NORMAL_LDR_DIRECTION_WEIGHT),
	            static_cast<double>(NORMAL_LDR_LAMBERT_WEIGHT));
	for (unsigned int i = 0; i < NORMAL_LDR_LIGHT_COUNT; i++)
	{
		std::printf("    light[%u] = (%.7f, %.7f, %.7f)\n", i,
		            static_cast<double>(normal_ldr_light_dirs[i][0]),
		            static_cast<double>(normal_ldr_light_dirs[i][1]),
		            static_cast<double>(normal_ldr_light_dirs[i][2]));
	}

	double angle_sum = 0.0;
	double shade_sum = 0.0;
	double local_cost_sum = 0.0;
	double codec_cost_sum = 0.0;
	float max_angle_deg = 0.0f;
	float max_shade = 0.0f;
	unsigned int scored_texels = 0;
	unsigned int outside_circle_texels = 0;
	bool failed = false;

	for (unsigned int by = 0; by < blocks_y; by++)
	{
		for (unsigned int bx = 0; bx < blocks_x; bx++)
		{
			size_t block_index = (static_cast<size_t>(by) * blocks_x) + bx;
			const uint8_t* physical = blocks.data() + (block_index * 16);

			symbolic_compressed_block symbolic;
			physical_to_symbolic(bsd, physical, symbolic);

			image_block decoded {};
			decoded.texel_count = bsd.texel_count;
			decoded.decode_unorm8 = false;
			bool valid = decompress_symbolic_block(
			    ASTCENC_PRF_LDR, bsd, bx * block[0], by * block[1], 0, symbolic, decoded);
			if (!valid)
			{
				std::fprintf(stderr, "ERROR: block (%u,%u) decoded as an error block\n", bx, by);
				failed = true;
				continue;
			}

			// Build an input block matching the encoder's -normal channel mapping (X in R, Y in A)
			image_block input {};
			input.texel_count = bsd.texel_count;
			input.decode_unorm8 = false;
			input.pos_x = bx * block[0];
			input.pos_y = by * block[1];
			input.pos_z = 0;
			input.channel_weight = vfloat4(1.0f);

			unsigned int active_x = static_cast<unsigned int>(astc::min(
			    static_cast<size_t>(block[0]), static_cast<size_t>(dim[0]) - (bx * block[0])));
			unsigned int active_y = static_cast<unsigned int>(astc::min(
			    static_cast<size_t>(block[1]), static_cast<size_t>(dim[1]) - (by * block[1])));
			input.normal_active_count = static_cast<uint8_t>(active_x * active_y);

			for (unsigned int ty = 0; ty < block[1]; ty++)
			{
				for (unsigned int tx = 0; tx < block[0]; tx++)
				{
					unsigned int t = (ty * block[0]) + tx;
					size_t ix = astc::min(static_cast<size_t>(bx * block[0]) + tx,
					                      static_cast<size_t>(dim[0]) - 1);
					size_t iy = astc::min(static_cast<size_t>(by * block[1]) + ty,
					                      static_cast<size_t>(dim[1]) - 1);
					const uint8_t* px = &source.rgba[(iy * dim[0] + ix) * 4];

					// TGA payload is BGRA; original normal X is R and Y is G
					float src_x = signed_unorm16(static_cast<float>(px[2]) * (65535.0f / 255.0f));
					float src_y = signed_unorm16(static_cast<float>(px[1]) * (65535.0f / 255.0f));
					input.data_r[t] = (src_x + 1.0f) * (65535.0f / 2.0f);
					input.data_a[t] = (src_y + 1.0f) * (65535.0f / 2.0f);
				}
			}

			float codec_cost = compute_symbolic_block_normal_ldr_error(config, bsd, symbolic, input);
			if (codec_cost >= ERROR_CALC_DEFAULT)
			{
				std::fprintf(stderr, "ERROR: block (%u,%u) rejected by the normal metric\n", bx, by);
				failed = true;
				continue;
			}

			double block_angle_sum = 0.0;
			double block_shade_sum = 0.0;
			double block_local_cost = 0.0;

			for (unsigned int t = 0; t < input.normal_active_count; t++)
			{
				float src_xy[2];
				float dec_xy[2];
				src_xy[0] = signed_unorm16(input.data_r[t]);
				src_xy[1] = signed_unorm16(input.data_a[t]);
				// The decoder emits [0,1] floats; convert back to UNORM16 before the signed remap
				dec_xy[0] = signed_unorm16(decoded.data_r[t] * 65535.0f);
				dec_xy[1] = signed_unorm16(decoded.data_a[t] * 65535.0f);

				float src_n[3];
				float dec_n[3];
				bool src_outside;
				bool dec_outside;
				reconstruct(src_xy[0], src_xy[1], src_n, src_outside);
				reconstruct(dec_xy[0], dec_xy[1], dec_n, dec_outside);
				if (dec_outside)
				{
					outside_circle_texels++;
				}

				float dot = astc::clamp(
				    (src_n[0] * dec_n[0]) + (src_n[1] * dec_n[1]) + (src_n[2] * dec_n[2]),
				    -1.0f, 1.0f);
				float angle_deg = std::acos(dot) * (180.0f / PI);
				max_angle_deg = astc::max(max_angle_deg, angle_deg);

				float shade = 0.0f;
				for (unsigned int i = 0; i < NORMAL_LDR_LIGHT_COUNT; i++)
				{
					const float* light = normal_ldr_light_dirs[i];
					float src_dot = (src_n[0] * light[0]) + (src_n[1] * light[1]) + (src_n[2] * light[2]);
					float dec_dot = (dec_n[0] * light[0]) + (dec_n[1] * light[1]) + (dec_n[2] * light[2]);
					float diff = astc::max(0.0f, src_dot) - astc::max(0.0f, dec_dot);
					shade += diff * diff;
				}
				max_shade = astc::max(max_shade, shade);

				float local_cost = local_texel_cost(src_n, dec_n);
				block_angle_sum += angle_deg;
				block_shade_sum += shade;
				block_local_cost += local_cost;
			}

			double local_delta = block_local_cost - static_cast<double>(codec_cost);
			bool is_nonconst = symbolic.block_type == SYM_BTYPE_NONCONST;
			unsigned int plane_count = is_nonconst
			        ? (bsd.get_block_mode(symbolic.block_mode).is_dual_plane ? 2u : 1u)
			        : 0u;
			std::printf("  block (%u,%u): texels=%u type=%s planes=%u "
			            "mean_angle_deg=%.4f mean_lambert_sq=%.6f cost_local=%.6f cost_codec=%.6f\n",
			            bx, by, input.normal_active_count,
			            symbolic.block_type == SYM_BTYPE_CONST_U16 ? "const_u16" :
			            symbolic.block_type == SYM_BTYPE_CONST_F16 ? "const_f16" : "nonconst",
			            plane_count,
			            block_angle_sum / input.normal_active_count,
			            block_shade_sum / input.normal_active_count,
			            block_local_cost, static_cast<double>(codec_cost));

			if (std::fabs(local_delta) > 1.0e-4 * astc::max(1.0, block_local_cost))
			{
				std::fprintf(stderr, "ERROR: block (%u,%u) local/codec metric mismatch (%.8f)\n",
				             bx, by, local_delta);
				failed = true;
			}

			angle_sum += block_angle_sum;
			shade_sum += block_shade_sum;
			local_cost_sum += block_local_cost;
			codec_cost_sum += codec_cost;
			scored_texels += input.normal_active_count;
		}
	}

	if (scored_texels == 0)
	{
		std::fprintf(stderr, "ERROR: no texels scored\n");
		return 1;
	}

	std::printf("summary:\n");
	std::printf("  scored texels:           %u\n", scored_texels);
	std::printf("  projected outside circle: %u\n", outside_circle_texels);
	std::printf("  mean angle error deg:    %.5f\n", angle_sum / scored_texels);
	std::printf("  max  angle error deg:    %.5f\n", static_cast<double>(max_angle_deg));
	std::printf("  mean Lambert sq error:   %.7f\n", shade_sum / scored_texels);
	std::printf("  max  Lambert sq error:   %.7f\n", static_cast<double>(max_shade));
	std::printf("  total local metric:      %.7f\n", local_cost_sum);
	std::printf("  total codec metric:      %.7f\n", codec_cost_sum);

	return failed ? 1 : 0;
}
