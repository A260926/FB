#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/glm.hpp>
#include <glm/gtc/color_space.hpp>
#include <glm/gtx/color_encoding.hpp>
#include <glm/gtx/color_encoding_config.hpp>

namespace
{
	// ROMM / ProPhoto RGB primaries on the D50 reference white: a non trivial
	// D65 to D50 adaptation case for the configuration driven path.
	glm::color_primaries makeProPhotoD50Primaries()
	{
		glm::color_primaries primaries;
		primaries.red = glm::dvec2(0.734699, 0.265301);
		primaries.green = glm::dvec2(0.159597, 0.840403);
		primaries.blue = glm::dvec2(0.036598, 0.000105);
		primaries.white = glm::dvec2(0.34567, 0.35850);
		return primaries;
	}

	// Mirrors the shader example: walk the flat column-major array one column
	// at a time, so the CPU debug view and the GPU use the same arithmetic.
	glm::dvec3 shaderLikeApply(glm::color_encoding_constants const& constants,
		glm::dvec3 const& color)
	{
		glm::dvec3 result(0.0);
		for(int column = 0; column < 3; ++column)
			for(int row = 0; row < 3; ++row)
				result[row] += constants.linear_matrix[column * 3 + row] * color[column];
		return result;
	}
}

int main() {
    // --- Legacy fixed-matrix path: values stay numerically compatible. ---
    glm::dvec3 neutral = glm::convertD65XYZToD50XYZ(glm::dvec3(0.95047,1.0,1.08883));
    assert(0.96 < neutral.x && neutral.x < 0.98);
    assert(std::abs(neutral.y - 1.0) < 0.005);
    assert(std::abs(neutral.z - 0.825) < 0.005);
    const glm::dvec3 mid(0.5);
    auto linear = glm::convertSRGBToLinear(mid);
    assert(std::abs(linear.x - 0.21404) < 0.0001);
    assert(glm::length(glm::convertLinearToSRGB(linear) - mid) < 3e-5);
    std::printf("glm color legacy_xyz=%.3f,%.3f,%.3f srgb_roundtrip=pass\n", neutral.x, neutral.y, neutral.z);

    // --- New configuration driven path: sRGB D65 storage to linear ProPhoto D50. ---
    glm::color_encoding_config const source =
        glm::make_srgb_d65_config(glm::color_transfer::srgb);
    glm::color_encoding_config const target{makeProPhotoD50Primaries(),
        glm::color_transfer::linear};

    glm::color_encoding_transform transform;
    glm::color_encoding_status const status =
        glm::build_color_encoding_transform(transform, source, target, true);
    assert(status == glm::color_encoding_status::success);
    assert(transform.valid && transform.white_adapted);

    // The source white maps onto the target white after Bradford adaptation.
    glm::dvec3 const adaptedWhite = transform.linear_matrix() * glm::dvec3(1.0);
    assert(glm::length(adaptedWhite - glm::dvec3(1.0)) < 1e-6);

    // A failed rebuild must not destroy the transform already in use.
    glm::color_encoding_config broken = source;
    broken.primaries.red.x = std::numeric_limits<double>::quiet_NaN();
    glm::dmat3 const preserved = transform.linear_matrix();
    assert(glm::build_color_encoding_transform(transform, broken, target, true)
        == glm::color_encoding_status::non_finite_value);
    assert(transform.linear_matrix() == preserved);

    // CPU and shader read one generated definition.
    glm::color_encoding_constants const constants =
        glm::export_color_encoding_constants(transform);
    glm::dvec3 const stored(0.7, 0.4, 0.2);
    glm::dvec3 const cpuConverted = glm::convert_encoded_color(stored, transform);
    glm::dvec3 const shaderConverted = shaderLikeApply(constants,
        glm::decode_color_transfer(stored, glm::color_transfer::srgb));
    assert(glm::length(cpuConverted - shaderConverted) < 1e-12);

    // Associated alpha: unassociate before decoding, re-associate after encoding.
    glm::rgba_options association;
    association.input = glm::alpha_association::associated;
    association.output = glm::alpha_association::associated;
    glm::dvec4 const premultiplied(0.35, 0.2, 0.1, 0.5);
    glm::dvec4 const convertedRgba =
        glm::convert_encoded_color(premultiplied, transform, association);
    assert(std::abs(convertedRgba.w - 0.5) < 1e-12);
    assert(convertedRgba.x >= 0.0 && convertedRgba.y >= 0.0 && convertedRgba.z >= 0.0);
    glm::dvec4 const invisible(0.7, 0.7, 0.7, 0.0);
    assert(glm::convert_encoded_color(invisible, transform, association)
        == glm::dvec4(0.0, 0.0, 0.0, 0.0));

    std::printf("%s", glm::make_glsl_color_encoding_snippet(transform, association).c_str());
    std::printf("glm color config path: build, fallback, rgba and shader constants=pass\n");
}
