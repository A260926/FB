/// GLM_GTX_color_encoding_config tests
///
/// The matrix-vector work below deliberately walks the flat column-major array
/// one column at a time, the exact memory pattern a shader would see after the
/// mat3 uniform upload, so no graphics device is required.
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/glm.hpp>
#include <glm/gtc/color_space.hpp>
#include <glm/gtx/color_encoding.hpp>
#include <glm/gtx/color_encoding_config.hpp>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

namespace
{
	// Values produced by task_support/reference_color_encoding.py, an
	// independent standard-library implementation with no GLM dependency.
	const double ref_srgb_rgb_to_xyz[9] = {
		0.4123907992659593, 0.21263900587151024, 0.01933081871559182,
		0.357584339383878, 0.715168678767756, 0.11919477979462598,
		0.1804807884018343, 0.07219231536073371, 0.9505321522496607};
	const double ref_srgb_adapted_d50_rgb_to_xyz[9] = {
		0.4360263068608693, 0.22247793900105126, 0.01392595934556525,
		0.3850980403445353, 0.7168989791931859, 0.09709057349527704,
		0.143087636869092, 0.06062311791890594, 0.7141716977367867};
	const double ref_srgb_to_prophoto[9] = {
		0.5292895610810259, 0.09835974698749575, 0.01687609919678579,
		0.33011760183111427, 0.8734767617713238, 0.11765869113361326,
		0.1405928166880028, 0.028163550233813908, 0.8654651443012472};
	const double ref_srgb_to_prophoto_no_adapt[9] = {
		0.4997161063295934, 0.09650385720853329, 0.023425949057024865,
		0.29239826515718614, 0.8863049826556046, 0.14444555507005172,
		0.1758849309651113, 0.03009909294319929, 1.1518972943295247};
	const double ref_srgb_to_p3[9] = {
		0.8382724286000237, 0.033103341529647265, 0.017082630721120033,
		0.1796020538051635, 0.9617619998790471, 0.07239744066396339,
		-0.017874482405187367, 0.00513465859130573, 0.9105199286149165};
	const double ref_no_adapt_white[3] = {
		0.9679993024518908, 1.0129079328073372, 1.3197687984566013};
	const double ref_encoded_prophoto[3] = {
		0.2856320542394213, 0.16105376591023124, 0.051844431271852225};
	const double ref_associated_rgba[4] = {
		0.14281602711971064, 0.08052688295511562, 0.025922215635926112, 0.5};
	const double ref_blended_edge[3] = {
		0.4336787732142061, 0.4146917904088726, 0.44523410543329495};

	bool close(double a, double b, double eps = 1e-10)
	{
		return std::abs(a - b) <= eps * (1.0 + std::max(std::abs(a), std::abs(b)));
	}

	void check_array(double const* got, double const* ref, std::size_t count,
		char const* what, double eps = 1e-10)
	{
		for(std::size_t i = 0; i < count; ++i)
		{
			if(!close(got[i], ref[i], eps))
			{
				std::printf("FAIL %s[%zu]: got %.17g ref %.17g\n",
					what, i, got[i], ref[i]);
				assert(false);
			}
		}
	}

	// Shader-style application of a flat column-major mat3: the inner loop
	// visits storage column by storage column, exactly like GLSL mat3 * vec3.
	glm::dvec3 shader_mat3_vec3(double const matrix[9], glm::dvec3 const& v)
	{
		glm::dvec3 result(0.0);
		for(int column = 0; column < 3; ++column)
		{
			double const column_weight = v[column];
			for(int row = 0; row < 3; ++row)
				result[row] += matrix[column * 3 + row] * column_weight;
		}
		return result;
	}

	glm::color_primaries prophoto_d50()
	{
		glm::color_primaries primaries;
		primaries.red = glm::dvec2(0.734699, 0.265301);
		primaries.green = glm::dvec2(0.159597, 0.840403);
		primaries.blue = glm::dvec2(0.036598, 0.000105);
		primaries.white = glm::dvec2(0.34567, 0.35850);
		return primaries;
	}

	glm::color_primaries display_p3_d65()
	{
		glm::color_primaries primaries;
		primaries.red = glm::dvec2(0.6800, 0.3200);
		primaries.green = glm::dvec2(0.2650, 0.6900);
		primaries.blue = glm::dvec2(0.1550, 0.0600);
		primaries.white = glm::dvec2(0.3127, 0.3290);
		return primaries;
	}

	void test_primaries_against_reference()
	{
		glm::color_encoding_config const srgb = glm::make_srgb_d65_config(glm::color_transfer::srgb);
		glm::color_encoding_config prophoto;
		prophoto.primaries = prophoto_d50();
		prophoto.transfer = glm::color_transfer::linear;

		glm::color_encoding_transform const forward =
			glm::make_color_encoding_transform(srgb, prophoto, true);
		assert(forward.valid);
		assert(forward.white_adapted);
		assert(forward.source_transfer == glm::color_transfer::srgb);
		assert(forward.target_transfer == glm::color_transfer::linear);

		glm::color_encoding_constants const constants =
			glm::export_color_encoding_constants(forward);
		check_array(constants.linear_matrix, ref_srgb_to_prophoto, 9, "d65->d50 matrix");

		// The same flat constants must drive the shader-style evaluation.
		glm::dvec3 const sample(0.8, 0.25, 0.12);
		glm::dvec3 const via_glm = forward.linear_matrix() * sample;
		glm::dvec3 const via_shader = shader_mat3_vec3(constants.linear_matrix, sample);
		assert(glm::length(via_glm - via_shader) < 1e-14);

		// RGB to XYZ of the source alone matches the independently derived sRGB
		// matrix. A same-white build keeps rgb_to_xyz free of Bradford adaptation.
		glm::color_encoding_transform const unadapted =
			glm::make_color_encoding_transform(srgb, srgb, true);
		assert(unadapted.valid && !unadapted.white_adapted);
		double source_flat[9];
		for(int c = 0; c < 3; ++c)
			for(int r = 0; r < 3; ++r)
				source_flat[c * 3 + r] = unadapted.rgb_to_xyz[c][r];
		check_array(source_flat, ref_srgb_rgb_to_xyz, 9, "srgb rgb->xyz");

		// The Bradford adapted source matrix matches the independent reference too.
		double adapted_flat[9];
		for(int c = 0; c < 3; ++c)
			for(int r = 0; r < 3; ++r)
				adapted_flat[c * 3 + r] = forward.rgb_to_xyz[c][r];
		check_array(adapted_flat, ref_srgb_adapted_d50_rgb_to_xyz, 9,
			"bradford adapted rgb->xyz");

		// Adaptation must land the source white, RGB (1,1,1), on target white (1,1,1).
		glm::dvec3 const mapped_white = shader_mat3_vec3(constants.linear_matrix, glm::dvec3(1.0));
		assert(glm::length(mapped_white - glm::dvec3(1.0)) < 1e-6);

		// Absolute XYZ mode keeps the source matrix and skips the Bradford pass.
		glm::color_encoding_transform const absolute =
			glm::make_color_encoding_transform(srgb, prophoto, false);
		assert(absolute.valid && !absolute.white_adapted);
		// Absolute mode preserves the same source RGB->XYZ basis, only the
		// intermediate Bradford adaptation is skipped.
		assert(absolute.rgb_to_xyz == unadapted.rgb_to_xyz);
		glm::color_encoding_constants const absolute_constants =
			glm::export_color_encoding_constants(absolute);
		check_array(absolute_constants.linear_matrix, ref_srgb_to_prophoto_no_adapt, 9,
			"absolute xyz matrix");
		glm::dvec3 const absolute_white =
			shader_mat3_vec3(absolute_constants.linear_matrix, glm::dvec3(1.0));
		check_array(&absolute_white[0], ref_no_adapt_white, 3, "absolute white");
	}

	void test_same_white_different_primaries()
	{
		glm::color_encoding_config const srgb = glm::make_srgb_d65_config(glm::color_transfer::linear);
		glm::color_encoding_config p3;
		p3.primaries = display_p3_d65();
		p3.transfer = glm::color_transfer::linear;

		glm::color_encoding_transform const transform =
			glm::make_color_encoding_transform(srgb, p3, true);
		assert(transform.valid);
		// Equal white points must not pay for an approximate adaptation pass.
		assert(!transform.white_adapted);
		glm::color_encoding_constants const constants =
			glm::export_color_encoding_constants(transform);
		check_array(constants.linear_matrix, ref_srgb_to_p3, 9, "same-white matrix");

		// The negative coefficient is preserved: output mapping, not this layer,
		// is responsible for gamut clamping.
		assert(constants.linear_matrix[6] < 0.0);

		// A configuration converted to itself collapses to the identity matrix.
		glm::color_encoding_transform const self =
			glm::make_color_encoding_transform(srgb, srgb, true);
		assert(self.valid && !self.white_adapted);
		glm::dmat3 const self_matrix = self.linear_matrix();
		for(int c = 0; c < 3; ++c)
			for(int r = 0; r < 3; ++r)
				assert(std::abs(self_matrix[c][r] - (c == r ? 1.0 : 0.0)) < 1e-12);
	}

	void test_inverse_roundtrip()
	{
		glm::color_encoding_config const srgb = glm::make_srgb_d65_config(glm::color_transfer::linear);
		glm::color_encoding_config prophoto;
		prophoto.primaries = prophoto_d50();
		prophoto.transfer = glm::color_transfer::linear;

		glm::color_encoding_transform const forward =
			glm::make_color_encoding_transform(srgb, prophoto, true);
		glm::color_encoding_transform const reverse =
			glm::make_color_encoding_transform(prophoto, srgb, true);
		assert(forward.valid && reverse.valid);

		// Each direction derives its own Bradford approximation, so composing the
		// two rebuilds the identity only up to the accuracy of the chromatic
		// adaptation (the independent Python reference shows the same ~1e-7 level).
		glm::dmat3 const roundtrip = reverse.linear_matrix() * forward.linear_matrix();
		glm::dvec3 const samples[] = {
			glm::dvec3(0.8, 0.25, 0.12),
			glm::dvec3(0.0, 1.0, 0.0),
			glm::dvec3(1.4, -0.2, 0.7)};
		for(glm::dvec3 const& sample : samples)
		{
			glm::dvec3 const restored = roundtrip * sample;
			assert(glm::length(restored - sample) < 1e-6);
		}

		// No adaptation in the loop: same-white spaces invert to machine precision.
		glm::color_encoding_config p3;
		p3.primaries = display_p3_d65();
		p3.transfer = glm::color_transfer::linear;
		glm::color_encoding_transform const to_p3 =
			glm::make_color_encoding_transform(srgb, p3, true);
		glm::color_encoding_transform const from_p3 =
			glm::make_color_encoding_transform(p3, srgb, true);
		assert(!to_p3.white_adapted && !from_p3.white_adapted);
		glm::dmat3 const exact_roundtrip = from_p3.linear_matrix() * to_p3.linear_matrix();
		for(glm::dvec3 const& sample : samples)
		{
			glm::dvec3 const restored = exact_roundtrip * sample;
			assert(glm::length(restored - sample) < 1e-12);
		}
	}

	void test_failures_keep_existing_transform()
	{
		glm::color_encoding_config const good = glm::make_srgb_d65_config();
		glm::color_encoding_transform working =
			glm::make_color_encoding_transform(good, good, true);
		assert(working.valid);
		glm::dmat3 const saved_matrix = working.linear_matrix();

		// Non-finite chromaticity: NaN and infinity are both rejected.
		glm::color_encoding_config bad = good;
		bad.primaries.red.x = std::numeric_limits<double>::quiet_NaN();
		glm::color_encoding_status status =
			glm::build_color_encoding_transform(working, bad, good, true);
		assert(status == glm::color_encoding_status::non_finite_value);
		assert(working.valid && working.linear_matrix() == saved_matrix);

		bad = good;
		bad.primaries.white.y = std::numeric_limits<double>::infinity();
		status = glm::build_color_encoding_transform(working, bad, good, true);
		assert(status == glm::color_encoding_status::non_finite_value);
		assert(working.valid && working.linear_matrix() == saved_matrix);

		// Singular primary basis: three collinear chromaticities.
		bad = good;
		bad.primaries.red = glm::dvec2(0.60, 0.30);
		bad.primaries.green = glm::dvec2(0.61, 0.31);
		bad.primaries.blue = glm::dvec2(0.62, 0.32);
		status = glm::build_color_encoding_transform(working, bad, good, true);
		assert(status == glm::color_encoding_status::singular_primaries);
		assert(working.valid && working.linear_matrix() == saved_matrix);

		// White point outside the primary triangle: no positive white ratios.
		bad = good;
		bad.primaries.white = glm::dvec2(0.05, 0.05);
		status = glm::build_color_encoding_transform(working, bad, good, true);
		assert(status == glm::color_encoding_status::white_point_unreachable);
		assert(working.valid && working.linear_matrix() == saved_matrix);

		// The value-returning builder reports the failure as an invalid identity result.
		glm::color_encoding_transform const failed =
			glm::make_color_encoding_transform(bad, good, true);
		assert(!failed.valid);
		assert(failed.rgb_to_xyz == glm::dmat3(1.0));
		assert(failed.xyz_to_rgb == glm::dmat3(1.0));
	}

	void test_transfer_functions()
	{
		// Standard sRGB range stays numerically compatible with the legacy path.
		glm::dvec3 const mid(0.5);
		glm::dvec3 const legacy_linear = glm::convertSRGBToLinear(mid);
		glm::dvec3 const new_linear =
			glm::decode_color_transfer(mid, glm::color_transfer::srgb);
		assert(glm::length(legacy_linear - new_linear) < 1e-4);
		glm::dvec3 const re_encoded =
			glm::encode_color_transfer(new_linear, glm::color_transfer::srgb);
		assert(glm::length(re_encoded - mid) < 1e-5);

		// Out of domain: the same piecewise curve on the magnitude, sign restored.
		assert(close(glm::decode_color_transfer(glm::dvec3(-0.7),
			glm::color_transfer::srgb).x, -0.44798841244188325));
		assert(close(glm::decode_color_transfer(glm::dvec3(1.6),
			glm::color_transfer::srgb).x, 2.9465193151562286));
		assert(close(glm::encode_color_transfer(glm::dvec3(-0.5),
			glm::color_transfer::srgb).x, -0.7353606352856508));
		assert(close(glm::encode_color_transfer(glm::dvec3(1.8),
			glm::color_transfer::srgb).x, 1.2927653959436223));

		// Sign preserving round trip beyond the standard interval. The encode
		// exponent is the legacy 0.41666 (not exactly 1/2.4), so agreement is
		// limited by that approximation rather than by floating point.
		glm::dvec3 const extreme(-1.3);
		glm::dvec3 const recovered = glm::decode_color_transfer(
			glm::encode_color_transfer(extreme, glm::color_transfer::srgb),
			glm::color_transfer::srgb);
		assert(glm::length(recovered - extreme) < 1e-5);

		// Linear transfer is the identity.
		glm::dvec3 const light(0.3, 1.7, -0.4);
		assert(glm::decode_color_transfer(light, glm::color_transfer::linear) == light);
		assert(glm::encode_color_transfer(light, glm::color_transfer::linear) == light);
	}

	void test_encoded_pipeline_and_rgba()
	{
		glm::color_encoding_config const srgb = glm::make_srgb_d65_config(glm::color_transfer::srgb);
		glm::color_encoding_config prophoto;
		prophoto.primaries = prophoto_d50();
		prophoto.transfer = glm::color_transfer::linear;
		glm::color_encoding_transform const transform =
			glm::make_color_encoding_transform(srgb, prophoto, true);

		glm::dvec3 const encoded(0.7, 0.4, 0.2);
		glm::dvec3 const linear = glm::convert_encoded_color(encoded, transform);
		check_array(&linear[0], ref_encoded_prophoto, 3, "encoded pipeline");

		// Associated input and output, shared alpha.
		glm::rgba_options associated;
		associated.input = glm::alpha_association::associated;
		associated.output = glm::alpha_association::associated;
		glm::dvec4 const premultiplied(0.35, 0.2, 0.1, 0.5);
		glm::dvec4 const converted =
			glm::convert_encoded_color(premultiplied, transform, associated);
		check_array(&converted[0], ref_associated_rgba, 4, "associated rgba");

		// Associated zero alpha is transparent black; hidden RGB never leaks.
		glm::dvec4 const invisible(0.7, 0.7, 0.7, 0.0);
		glm::dvec4 const cleared =
			glm::convert_encoded_color(invisible, transform, associated);
		assert(cleared == glm::dvec4(0.0, 0.0, 0.0, 0.0));

		// Straight zero alpha still converts the stored color.
		glm::rgba_options straight;
		glm::dvec4 const straight_invisible(0.7, 0.7, 0.7, 0.0);
		glm::dvec4 const straight_out =
			glm::convert_encoded_color(straight_invisible, transform, straight);
		assert(straight_out.w == 0.0 && glm::length(glm::dvec3(straight_out)) > 0.0);

		// Unassociated-to-associated must equal premultiplying the straight result.
		glm::rgba_options un_to_assoc;
		un_to_assoc.input = glm::alpha_association::unassociated;
		un_to_assoc.output = glm::alpha_association::associated;
		glm::dvec4 const straight_color(0.7, 0.4, 0.2, 0.5);
		glm::dvec4 const assoc_out =
			glm::convert_encoded_color(straight_color, transform, un_to_assoc);
		glm::dvec4 const straight_also =
			glm::convert_encoded_color(straight_color, transform, straight);
		assert(std::abs(assoc_out.x - straight_also.x * 0.5) < 1e-12);
		assert(assoc_out.w == 0.5);
	}

	void test_shared_alpha_compositing()
	{
		glm::color_encoding_config const srgb = glm::make_srgb_d65_config(glm::color_transfer::srgb);
		glm::color_encoding_config prophoto;
		prophoto.primaries = prophoto_d50();
		prophoto.transfer = glm::color_transfer::linear;
		glm::color_encoding_transform const transform =
			glm::make_color_encoding_transform(srgb, prophoto, true);

		// Antialias edge: a half-coverage fragment over an opaque backdrop.
		glm::dvec4 const foreground(0.35, 0.2, 0.1, 0.5);
		glm::dvec4 const background(0.9, 0.9, 0.95, 1.0);
		glm::dvec3 const fg_linear =
			glm::convert_encoded_color(glm::dvec3(foreground), transform);
		glm::dvec3 const bg_linear =
			glm::convert_encoded_color(glm::dvec3(background), transform);
		glm::dvec3 const blended =
			foreground.w * fg_linear + (1.0 - foreground.w) * bg_linear;
		check_array(&blended[0], ref_blended_edge, 3, "translucent edge");
	}

	void test_legacy_entry_points_unchanged()
	{
		// The fixed-matrix path that example/color.cpp relies on still works.
		glm::dvec3 const neutral =
			glm::convertD65XYZToD50XYZ(glm::dvec3(0.95047, 1.0, 1.08883));
		assert(0.96 < neutral.x && neutral.x < 0.98);
		assert(std::abs(neutral.y - 1.0) < 0.005);
		assert(std::abs(neutral.z - 0.825) < 0.005);
	}

	void test_shader_snippet_shares_constants()
	{
		glm::color_encoding_config const srgb = glm::make_srgb_d65_config(glm::color_transfer::srgb);
		glm::color_encoding_config prophoto;
		prophoto.primaries = prophoto_d50();
		prophoto.transfer = glm::color_transfer::linear;
		glm::color_encoding_transform const transform =
			glm::make_color_encoding_transform(srgb, prophoto, true);

		glm::rgba_options options;
		options.input = glm::alpha_association::associated;
		std::string const snippet = glm::make_glsl_color_encoding_snippet(transform, options);
		assert(snippet.find("mat3 color_linear_matrix") != std::string::npos);
		assert(snippet.find("color_source_transfer = 1") != std::string::npos);
		assert(snippet.find("color_white_adapted = true") != std::string::npos);
		assert(snippet.find("color_input_associated = 1") != std::string::npos);

		// Every matrix coefficient emitted to the shader is the CPU constant.
		glm::dmat3 const matrix = transform.linear_matrix();
		for(int c = 0; c < 3; ++c)
		{
			for(int r = 0; r < 3; ++r)
			{
				char printed[64];
				std::snprintf(printed, sizeof(printed), "%.17g", matrix[c][r]);
				assert(snippet.find(printed) != std::string::npos);
			}
		}
	}
}

int main()
{
	test_primaries_against_reference();
	test_same_white_different_primaries();
	test_inverse_roundtrip();
	test_failures_keep_existing_transform();
	test_transfer_functions();
	test_encoded_pipeline_and_rgba();
	test_shared_alpha_compositing();
	test_legacy_entry_points_unchanged();
	test_shader_snippet_shares_constants();
	std::printf("gtx_color_encoding_config: all tests passed\n");
	return 0;
}
