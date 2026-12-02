/// @ref gtx_color_encoding
/// @file glm/gtx/color_encoding_config.hpp
///
/// @see core (dependence)
/// @see gtx_color_encoding (dependence)
///
/// @defgroup gtx_color_encoding_config GLM_GTX_color_encoding_config
/// @ingroup gtx
///
/// Include <glm/gtx/color_encoding_config.hpp> to use the features of this extension.
///
/// @brief Build RGB color space conversions from actual configurations (primaries,
/// white point and transfer function) instead of a handful of fixed matrices.
///
/// The generated constants are plain column-major GLM matrices, so a CPU debug
/// view and a shader can consume literally the same values.

#pragma once

// Dependencies
#include "../detail/setup.hpp"
#include "../detail/qualifier.hpp"
#include "../glm.hpp"
#include <limits>
#include <string>

#ifndef GLM_ENABLE_EXPERIMENTAL
#	error "GLM: GLM_GTX_color_encoding_config is an experimental extension and may change in the future. Use #define GLM_ENABLE_EXPERIMENTAL before including it, if you really want to use it."
#elif GLM_MESSAGES == GLM_ENABLE && !defined(GLM_EXT_INCLUDED)
#	pragma message("GLM: GLM_GTX_color_encoding_config extension included")
#endif

namespace glm
{
	/// @addtogroup gtx_color_encoding_config
	/// @{

	/// Transfer function applied between the stored encoding and the linear light domain.
	enum class color_transfer : int
	{
		/// Samples already live in the linear light domain; the transfer is the identity.
		linear,
		/// IEC 61966-2-1 sRGB transfer function. Out of [0, 1] values follow the same
		/// piecewise curve on their absolute value and get their sign restored, so the
		/// conversion itself never swallows light quantities.
		srgb
	};

	/// Whether the RGB channels of an RGBA color are premultiplied by the alpha channel.
	enum class alpha_association : int
	{
		/// Straight (non-premultiplied) color: RGB is independent of alpha.
		unassociated,
		/// Premultiplied color: RGB is already scaled by alpha.
		associated
	};

	/// Why a transform could not be built from the supplied configurations.
	enum class color_encoding_status : int
	{
		success,
		/// One of the chromaticities, white points or derived values is not finite.
		non_finite_value,
		/// The three primary chromaticities are collinear or too close to collinear
		/// to define an invertible RGB basis.
		singular_primaries,
		/// The white point cannot be reached with the primaries, either because the
		/// required ratios do not exist or because one of them is zero or negative.
		white_point_unreachable
	};

	/// CIE 1931 xy chromaticities describing an RGB color space.
	struct color_primaries
	{
		/// Red primary xy chromaticity.
		dvec2	red;
		/// Green primary xy chromaticity.
		dvec2	green;
		/// Blue primary xy chromaticity.
		dvec2	blue;
		/// Reference white point xy chromaticity.
		dvec2	white;
	};

	/// A complete color encoding: RGB primaries, white point and the transfer
	/// function used by the stored samples.
	struct color_encoding_config
	{
		color_primaries		primaries;
		color_transfer		transfer{color_transfer::linear};
	};

	/// The linear-domain matrices derived from a pair of configurations.
	///
	/// Every matrix is stored in GLM column-major order and maps column vectors,
	/// i.e. @c xyz = rgb_to_xyz * rgb. The full linear RGB to RGB transform is
	/// @c xyz_to_rgb * rgb_to_xyz, available through linear_matrix().
	struct color_encoding_transform
	{
		/// Linear source RGB to XYZ (after white point adaptation when enabled).
		dmat3	rgb_to_xyz{1.0};
		/// XYZ to linear target RGB, the inverse of the adapted source matrix.
		dmat3	xyz_to_rgb{1.0};
		/// Transfer function of the source samples.
		color_transfer	source_transfer{color_transfer::linear};
		/// Transfer function expected by the target samples.
		color_transfer	target_transfer{color_transfer::linear};
		/// True when a Bradford adaptation from the source white to the target white
		/// is part of the matrices. False for absolute XYZ or identical white points.
		bool	white_adapted{false};
		/// False when the builder failed; the matrices are left as the identity.
		bool	valid{false};

		/// Combined linear source RGB to linear target RGB matrix.
		GLM_FUNC_DECL dmat3 linear_matrix() const;

		/// A failed result: identity matrices, no adaptation, valid == false.
		GLM_FUNC_DECL static color_encoding_transform invalid();
	};

	/// Options controlling how the alpha channel is interpreted.
	struct rgba_options
	{
		alpha_association	input{alpha_association::unassociated};
		alpha_association	output{alpha_association::unassociated};
	};

	/// Flat, shader friendly export of a transform. The nine doubles follow GLM
	/// column-major storage and can be uploaded directly as a mat3 uniform.
	struct color_encoding_constants
	{
		double			linear_matrix[9];
		color_transfer	source_transfer;
		color_transfer	target_transfer;
		bool			white_adapted;
	};

	/// Standard sRGB / Rec. 709 primaries on the D65 white point.
	GLM_FUNC_DECL color_primaries make_srgb_d65_primaries();

	/// sRGB / Rec. 709 D65 configuration with the given transfer function.
	GLM_FUNC_DECL color_encoding_config make_srgb_d65_config(
		color_transfer transfer = color_transfer::srgb);

	/// Build a transform from @p source to @p target.
	///
	/// RGB to XYZ matrices are derived from the primaries and white points in the
	/// linear domain. When @p adapt_white_point is true and the white points differ,
	/// a Bradford chromatic adaptation is inserted between the two spaces; with it
	/// disabled the absolute XYZ values are preserved, and identical white points
	/// never pay for an adaptation pass.
	///
	/// On failure the returned transform reports the reason through valid / status
	/// and keeps identity matrices. Use the in-place overload to preserve an
	/// existing transform on failure.
	GLM_FUNC_DECL color_encoding_transform make_color_encoding_transform(
		color_encoding_config const& source,
		color_encoding_config const& target,
		bool adapt_white_point = true);

	/// In-place builder. Returns the status and only touches @p out on success,
	/// so a failed rebuild never destroys the transform currently in use.
	GLM_FUNC_DECL color_encoding_status build_color_encoding_transform(
		color_encoding_transform& out,
		color_encoding_config const& source,
		color_encoding_config const& target,
		bool adapt_white_point = true);

	/// Decode a stored color to the linear light domain using @p transfer.
	/// The vec4 overload leaves the alpha channel untouched.
	template<length_t L, typename T, qualifier Q>
	GLM_FUNC_DECL vec<L, T, Q> decode_color_transfer(
		vec<L, T, Q> const& color, color_transfer transfer);

	/// Encode a linear light color to its storage transfer function.
	/// The vec4 overload leaves the alpha channel untouched.
	template<length_t L, typename T, qualifier Q>
	GLM_FUNC_DECL vec<L, T, Q> encode_color_transfer(
		vec<L, T, Q> const& color, color_transfer transfer);

	/// Full RGB pipeline: source transfer decode, linear matrix, target transfer
	/// encode. Negative and above-one linear values are preserved by the transfers.
	template<typename T, qualifier Q>
	GLM_FUNC_DECL vec<3, T, Q> convert_encoded_color(
		vec<3, T, Q> const& color, color_encoding_transform const& transform);

	/// RGBA pipeline aware of associated and unassociated alpha.
	///
	/// Associated inputs are unassociated in storage space before decoding; the
	/// linear matrix only touches RGB and the result is re-associated after the
	/// target encode. An associated input with zero alpha comes straight back as
	/// transparent black, its hidden RGB is never used to recover a color.
	template<typename T, qualifier Q>
	GLM_FUNC_DECL vec<4, T, Q> convert_encoded_color(
		vec<4, T, Q> const& color,
		color_encoding_transform const& transform,
		rgba_options const& options);

	/// Flatten a transform into the constants shared by CPU code and shaders.
	GLM_FUNC_DECL color_encoding_constants export_color_encoding_constants(
		color_encoding_transform const& transform);

	/// Produce a GLSL snippet declaring the same mat3 constant and transfer mode
	/// defines as the CPU transform, so both sides read one generated definition.
	GLM_FUNC_DECL std::string make_glsl_color_encoding_snippet(
		color_encoding_transform const& transform,
		rgba_options const& options = rgba_options());

	/// @}
} //namespace glm

#include "color_encoding_config.inl"
