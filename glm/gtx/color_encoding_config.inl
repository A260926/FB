/// @ref gtx_color_encoding_config

#include <cmath>
#include <cstdio>
#include <string>

namespace glm
{
	namespace detail
	{
		// A primary basis is rejected when its determinant is smaller than this
		// fraction of the product of its column norms: the ratio is bounded by one
		// and is independent of the chromaticity scale.
		GLM_INLINE constexpr double color_primaries_singular_eps() { return 1e-12; }

		// White points closer than this in xy space are treated as identical.
		GLM_INLINE constexpr double color_white_point_eps() { return 1e-10; }

		GLM_INLINE bool color_is_finite_scalar(double x)
		{
			return std::isfinite(x);
		}

		template<length_t L, typename T, qualifier Q>
		GLM_FUNC_QUALIFIER bool color_all_finite(vec<L, T, Q> const& v)
		{
			for(length_t i = 0; i < L; ++i)
			{
				if(!std::isfinite(static_cast<double>(v[i])))
					return false;
			}
			return true;
		}

		// CIE xy chromaticity to an XYZ tristimulus normalized on Y = 1.
		GLM_FUNC_QUALIFIER dvec3 color_xy_to_xyz(dvec2 const& xy)
		{
			double const y = xy.y;
			return dvec3(xy.x / y, 1.0, (1.0 - xy.x - y) / y);
		}

		GLM_FUNC_QUALIFIER bool color_xy_equal(dvec2 const& a, dvec2 const& b)
		{
			return std::abs(a.x - b.x) <= color_white_point_eps()
				&& std::abs(a.y - b.y) <= color_white_point_eps();
		}

		// Bradford cone response matrix (Hunt, "The Reproduction of Colour").
		GLM_FUNC_QUALIFIER dmat3 color_bradford_matrix()
		{
			return dmat3(
				+0.8951, -0.7502, +0.0389,
				+0.2664, +1.7135, -0.0685,
				-0.1614, +0.0367, +1.0296);
		}

		GLM_FUNC_QUALIFIER dmat3 color_bradford_inverse_matrix()
		{
			return dmat3(
				+0.9869929, +0.4323053, -0.0085287,
				-0.1470543, +0.5183603, +0.0400428,
				+0.1599627, +0.0492912, +0.9684867);
		}

		// Derives the RGB to XYZ matrix of one encoding together with its white
		// point tristimulus. Returns false when the primaries are singular or the
		// white point cannot be synthesized from the primaries.
		GLM_FUNC_QUALIFIER bool color_rgb_to_xyz(
			color_primaries const& primaries,
			dmat3& rgb_to_xyz,
			dvec3& white_xyz,
			color_encoding_status& status)
		{
			dvec3 const r = color_xy_to_xyz(primaries.red);
			dvec3 const g = color_xy_to_xyz(primaries.green);
			dvec3 const b = color_xy_to_xyz(primaries.blue);
			white_xyz = color_xy_to_xyz(primaries.white);

			if(!color_all_finite(r) || !color_all_finite(g) || !color_all_finite(b) || !color_all_finite(white_xyz))
			{
				status = color_encoding_status::non_finite_value;
				return false;
			}

			// Columns are the unnormalized primary tristimuli.
			dmat3 const basis(r, g, b);
			double const det = determinant(basis);
			double const column_scale = length(r) * length(g) * length(b);
			if(!std::isfinite(det) || column_scale == 0.0
				|| std::abs(det) <= color_primaries_singular_eps() * column_scale)
			{
				status = color_encoding_status::singular_primaries;
				return false;
			}

			// The white point has to be a positive combination of the primaries.
			dvec3 const ratios = inverse(basis) * white_xyz;
			if(!color_all_finite(ratios))
			{
				status = color_encoding_status::non_finite_value;
				return false;
			}
			if(ratios.x <= 0.0 || ratios.y <= 0.0 || ratios.z <= 0.0)
			{
				status = color_encoding_status::white_point_unreachable;
				return false;
			}

			rgb_to_xyz = basis * dmat3(
				dvec3(ratios.x, 0.0, 0.0),
				dvec3(0.0, ratios.y, 0.0),
				dvec3(0.0, 0.0, ratios.z));
			return true;
		}

		// Bradford adaptation carrying the source white point tristimulus onto the
		// target one. Returns false if the cone ratios cannot be determined.
		GLM_FUNC_QUALIFIER bool color_bradford_adaptation(
			dvec3 const& source_white,
			dvec3 const& target_white,
			dmat3& adaptation)
		{
			dmat3 const bradford = color_bradford_matrix();
			dvec3 const source_cone = bradford * source_white;
			dvec3 const target_cone = bradford * target_white;

			if(source_cone.x == 0.0 || source_cone.y == 0.0 || source_cone.z == 0.0)
				return false;

			dvec3 const scale(
				target_cone.x / source_cone.x,
				target_cone.y / source_cone.y,
				target_cone.z / source_cone.z);
			if(!color_all_finite(scale))
				return false;

			dmat3 const diagonal(
				dvec3(scale.x, 0.0, 0.0),
				dvec3(0.0, scale.y, 0.0),
				dvec3(0.0, 0.0, scale.z));
			adaptation = color_bradford_inverse_matrix() * diagonal * bradford;
			return color_all_finite(adaptation[0])
				&& color_all_finite(adaptation[1])
				&& color_all_finite(adaptation[2]);
		}

		template<typename T>
		GLM_FUNC_QUALIFIER T color_srgb_decode_scalar(T value)
		{
			T const magnitude = abs(value);
			T linear;
			if(magnitude <= static_cast<T>(0.04045))
				linear = magnitude / static_cast<T>(12.92);
			else
				linear = static_cast<T>(std::pow(
					static_cast<double>((magnitude + static_cast<T>(0.055)) / static_cast<T>(1.055)),
					2.4));
			return sign(value) * linear;
		}

		template<typename T>
		GLM_FUNC_QUALIFIER T color_srgb_encode_scalar(T value)
		{
			// The encode exponent mirrors the legacy gtc_color_space curve
			// (0.41666 rather than the rounded 1/2.4), so standard range samples
			// keep the exact existing values and the out-of-domain extension
			// follows the very same piecewise curve.
			T const magnitude = abs(value);
			T encoded;
			if(magnitude <= static_cast<T>(0.0031308))
				encoded = static_cast<T>(12.92) * magnitude;
			else
				encoded = static_cast<T>(1.055) * static_cast<T>(std::pow(
					static_cast<double>(magnitude), 0.41666)) - static_cast<T>(0.055);
			return sign(value) * encoded;
		}

		template<typename T>
		GLM_FUNC_QUALIFIER T color_transfer_decode_scalar(T value, color_transfer transfer)
		{
			switch(transfer)
			{
			case color_transfer::srgb:
				return color_srgb_decode_scalar(value);
			case color_transfer::linear:
			default:
				return value;
			}
		}

		template<typename T>
		GLM_FUNC_QUALIFIER T color_transfer_encode_scalar(T value, color_transfer transfer)
		{
			switch(transfer)
			{
			case color_transfer::srgb:
				return color_srgb_encode_scalar(value);
			case color_transfer::linear:
			default:
				return value;
			}
		}
	}//namespace detail

	GLM_FUNC_QUALIFIER dmat3 color_encoding_transform::linear_matrix() const
	{
		return xyz_to_rgb * rgb_to_xyz;
	}

	GLM_FUNC_QUALIFIER color_encoding_transform color_encoding_transform::invalid()
	{
		color_encoding_transform result;
		result.rgb_to_xyz = dmat3(1.0);
		result.xyz_to_rgb = dmat3(1.0);
		result.source_transfer = color_transfer::linear;
		result.target_transfer = color_transfer::linear;
		result.white_adapted = false;
		result.valid = false;
		return result;
	}

	GLM_FUNC_QUALIFIER color_primaries make_srgb_d65_primaries()
	{
		color_primaries primaries;
		primaries.red = dvec2(0.6400, 0.3300);
		primaries.green = dvec2(0.3000, 0.6000);
		primaries.blue = dvec2(0.1500, 0.0600);
		primaries.white = dvec2(0.3127, 0.3290);
		return primaries;
	}

	GLM_FUNC_QUALIFIER color_encoding_config make_srgb_d65_config(color_transfer transfer)
	{
		color_encoding_config config;
		config.primaries = make_srgb_d65_primaries();
		config.transfer = transfer;
		return config;
	}

	GLM_FUNC_QUALIFIER color_encoding_status build_color_encoding_transform(
		color_encoding_transform& out,
		color_encoding_config const& source,
		color_encoding_config const& target,
		bool adapt_white_point)
	{
		color_primaries const& sp = source.primaries;
		color_primaries const& tp = target.primaries;
		dvec2 const points[8] = {
			sp.red, sp.green, sp.blue, sp.white,
			tp.red, tp.green, tp.blue, tp.white};
		for(int i = 0; i < 8; ++i)
		{
			if(!detail::color_is_finite_scalar(points[i].x)
				|| !detail::color_is_finite_scalar(points[i].y))
				return color_encoding_status::non_finite_value;
		}

		dmat3 source_rgb_to_xyz;
		dmat3 target_rgb_to_xyz;
		dvec3 source_white_xyz;
		dvec3 target_white_xyz;
		color_encoding_status status = color_encoding_status::success;
		if(!detail::color_rgb_to_xyz(sp, source_rgb_to_xyz, source_white_xyz, status))
			return status;
		if(!detail::color_rgb_to_xyz(tp, target_rgb_to_xyz, target_white_xyz, status))
			return status;

		bool const white_points_match = detail::color_xy_equal(sp.white, tp.white);
		dmat3 adapted_rgb_to_xyz = source_rgb_to_xyz;
		bool white_adapted = false;
		if(adapt_white_point && !white_points_match)
		{
			dmat3 adaptation;
			if(!detail::color_bradford_adaptation(source_white_xyz, target_white_xyz, adaptation))
				return color_encoding_status::white_point_unreachable;
			adapted_rgb_to_xyz = adaptation * source_rgb_to_xyz;
			white_adapted = true;
		}

		dmat3 const target_xyz_to_rgb = inverse(target_rgb_to_xyz);
		if(!detail::color_all_finite(target_xyz_to_rgb[0])
			|| !detail::color_all_finite(target_xyz_to_rgb[1])
			|| !detail::color_all_finite(target_xyz_to_rgb[2])
			|| !detail::color_all_finite(adapted_rgb_to_xyz[0])
			|| !detail::color_all_finite(adapted_rgb_to_xyz[1])
			|| !detail::color_all_finite(adapted_rgb_to_xyz[2]))
			return color_encoding_status::non_finite_value;

		// Only touch the caller's transform once every step has succeeded.
		out.rgb_to_xyz = adapted_rgb_to_xyz;
		out.xyz_to_rgb = target_xyz_to_rgb;
		out.source_transfer = source.transfer;
		out.target_transfer = target.transfer;
		out.white_adapted = white_adapted;
		out.valid = true;
		return color_encoding_status::success;
	}

	GLM_FUNC_QUALIFIER color_encoding_transform make_color_encoding_transform(
		color_encoding_config const& source,
		color_encoding_config const& target,
		bool adapt_white_point)
	{
		color_encoding_transform result = color_encoding_transform::invalid();
		color_encoding_status const status = build_color_encoding_transform(
			result, source, target, adapt_white_point);
		if(status != color_encoding_status::success)
			return color_encoding_transform::invalid();
		return result;
	}

	template<length_t L, typename T, qualifier Q>
	GLM_FUNC_QUALIFIER vec<L, T, Q> decode_color_transfer(
		vec<L, T, Q> const& color, color_transfer transfer)
	{
		vec<L, T, Q> result = color;
		length_t const channels = L < 4 ? L : 3;
		for(length_t i = 0; i < channels; ++i)
			result[i] = detail::color_transfer_decode_scalar(color[i], transfer);
		return result;
	}

	template<length_t L, typename T, qualifier Q>
	GLM_FUNC_QUALIFIER vec<L, T, Q> encode_color_transfer(
		vec<L, T, Q> const& color, color_transfer transfer)
	{
		vec<L, T, Q> result = color;
		length_t const channels = L < 4 ? L : 3;
		for(length_t i = 0; i < channels; ++i)
			result[i] = detail::color_transfer_encode_scalar(color[i], transfer);
		return result;
	}

	template<typename T, qualifier Q>
	GLM_FUNC_QUALIFIER vec<3, T, Q> convert_encoded_color(
		vec<3, T, Q> const& color, color_encoding_transform const& transform)
	{
		vec<3, T, Q> linear = decode_color_transfer(color, transform.source_transfer);
		linear = mat<3, 3, T, Q>(transform.linear_matrix()) * linear;
		return encode_color_transfer(linear, transform.target_transfer);
	}

	template<typename T, qualifier Q>
	GLM_FUNC_QUALIFIER vec<4, T, Q> convert_encoded_color(
		vec<4, T, Q> const& color,
		color_encoding_transform const& transform,
		rgba_options const& options)
	{
		T const alpha = color.w;

		// Associated zero alpha carries no color: emit transparent black directly.
		if(options.input == alpha_association::associated && alpha == static_cast<T>(0))
			return vec<4, T, Q>(static_cast<T>(0), static_cast<T>(0), static_cast<T>(0), alpha);

		vec<3, T, Q> rgb(color.x, color.y, color.z);
		if(options.input == alpha_association::associated)
			rgb /= alpha;

		rgb = decode_color_transfer(rgb, transform.source_transfer);
		rgb = mat<3, 3, T, Q>(transform.linear_matrix()) * rgb;
		rgb = encode_color_transfer(rgb, transform.target_transfer);

		if(options.output == alpha_association::associated)
			rgb *= alpha;
		return vec<4, T, Q>(rgb, alpha);
	}

	GLM_FUNC_QUALIFIER color_encoding_constants export_color_encoding_constants(
		color_encoding_transform const& transform)
	{
		color_encoding_constants constants;
		dmat3 const matrix = transform.linear_matrix();
		for(length_t column = 0; column < 3; ++column)
			for(length_t row = 0; row < 3; ++row)
				constants.linear_matrix[column * 3 + row] = matrix[column][row];
		constants.source_transfer = transform.source_transfer;
		constants.target_transfer = transform.target_transfer;
		constants.white_adapted = transform.white_adapted;
		return constants;
	}

	GLM_FUNC_QUALIFIER std::string make_glsl_color_encoding_snippet(
		color_encoding_transform const& transform,
		rgba_options const& options)
	{
		dmat3 const matrix = transform.linear_matrix();
		char buffer[2048];
		int const written = std::snprintf(buffer, sizeof(buffer),
			"// Generated by GLM_GTX_color_encoding_config, column-major mat3.\n"
			"const int COLOR_TRANSFER_LINEAR = %d;\n"
			"const int COLOR_TRANSFER_SRGB = %d;\n"
			"const int color_source_transfer = %d;\n"
			"const int color_target_transfer = %d;\n"
			"const bool color_white_adapted = %s;\n"
			"const int color_input_associated = %d;\n"
			"const int color_output_associated = %d;\n"
			"const mat3 color_linear_matrix = mat3(\n"
			"\tvec3(%.17g, %.17g, %.17g),\n"
			"\tvec3(%.17g, %.17g, %.17g),\n"
			"\tvec3(%.17g, %.17g, %.17g));\n",
			static_cast<int>(color_transfer::linear),
			static_cast<int>(color_transfer::srgb),
			static_cast<int>(transform.source_transfer),
			static_cast<int>(transform.target_transfer),
			transform.white_adapted ? "true" : "false",
			static_cast<int>(options.input),
			static_cast<int>(options.output),
			matrix[0][0], matrix[0][1], matrix[0][2],
			matrix[1][0], matrix[1][1], matrix[1][2],
			matrix[2][0], matrix[2][1], matrix[2][2]);
		// The fixed format stays well below the buffer for any finite mat3.
		assert(written > 0 && static_cast<std::size_t>(written) < sizeof(buffer));
		return std::string(buffer);
	}

}//namespace glm
