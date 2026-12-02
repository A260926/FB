// Example shader side of GLM_GTX_color_encoding_config.
//
// The constant block below is not hand written: the CPU side produces it with
// glm::make_glsl_color_encoding_snippet() and uploads (or pastes) the exact
// same column-major mat3 that the debug views use. Paste the generated block
// in place of this comment, for example:
//
// const int color_source_transfer = 1;   // 0 = linear, 1 = sRGB
// const int color_target_transfer = 0;
// const bool color_white_adapted = true;
// const int color_input_associated = 1;  // 0 = unassociated, 1 = associated
// const int color_output_associated = 1;
// const mat3 color_linear_matrix = mat3(vec3(...), vec3(...), vec3(...));

vec3 colorTransferDecode(vec3 color, int transfer)
{
	if (transfer == 0) // linear
		return color;

	// sRGB, extended out of [0, 1] by following the piecewise curve on the
	// absolute value and restoring the sign, so light quantities survive.
	vec3 magnitude = abs(color);
	vec3 linear = mix(
		magnitude / 12.92,
		pow((magnitude + 0.055) / 1.055, vec3(2.4)),
		greaterThan(magnitude, vec3(0.04045)));
	return sign(color) * linear;
}

vec3 colorTransferEncode(vec3 color, int transfer)
{
	if (transfer == 0) // linear
		return color;

	vec3 magnitude = abs(color);
	// Encode exponent 0.41666 matches the GLM gtc_color_space legacy curve, so
	// CPU and shader produce identical standard range values.
	vec3 encoded = mix(
		12.92 * magnitude,
		1.055 * pow(magnitude, vec3(0.41666)) - 0.055,
		greaterThan(magnitude, vec3(0.0031308)));
	return sign(color) * encoded;
}

vec4 convertEncodedColor(vec4 color)
{
	float alpha = color.a;

	// Associated zero alpha has no recoverable color: emit transparent black.
	if (color_input_associated == 1 && alpha == 0.0)
		return vec4(0.0, 0.0, 0.0, alpha);

	vec3 rgb = color.rgb;
	if (color_input_associated == 1)
		rgb /= alpha;

	rgb = colorTransferDecode(rgb, color_source_transfer);
	rgb = color_linear_matrix * rgb; // column-major mat3, same constants as the CPU
	rgb = colorTransferEncode(rgb, color_target_transfer);

	if (color_output_associated == 1)
		rgb *= alpha;
	return vec4(rgb, alpha);
}
