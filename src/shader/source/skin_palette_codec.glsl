// Shared low-rank skin palette codec.
// When SKIN_CODEC is enabled the current pose palette is decoded on the GPU
// from a mean palette (atlas row 0) plus the first skinCodecRank basis
// palettes (atlas rows 1..SKIN_CODEC_BASIS_COUNT) weighted by the per draw
// coefficients. The atlas is RGBA/FLOAT with width 4 * JOINT_COUNT and
// height 1 + SKIN_CODEC_BASIS_COUNT, every joint takes four RGBA texels
// (one matrix column each). When skinCodecRank is negative the caller has
// fallen back to the plain full palette and this chunk is not used.
@export clay.chunk.skin_palette_codec

#ifdef SKIN_CODEC

uniform sampler2D skinCodecTexture : ignore;
uniform int skinCodecRank : ignore;

#if SKIN_CODEC_BASIS_COUNT > 0
uniform float skinCodecCoefficients[SKIN_CODEC_BASIS_COUNT] : ignore;
#else
uniform float skinCodecCoefficients[1] : ignore;
#endif

vec4 skinCodecTexel(float x, float y)
{
    vec2 uv = (vec2(x, y) + 0.5)
        / vec2(float(4 * JOINT_COUNT), float(1 + SKIN_CODEC_BASIS_COUNT));
    return texture2D(skinCodecTexture, uv);
}

mat4 getSkinCodecMatrix(float idx)
{
    float x = idx * 4.0;
    mat4 skinMat = mat4(
        skinCodecTexel(x, 0.0),
        skinCodecTexel(x + 1.0, 0.0),
        skinCodecTexel(x + 2.0, 0.0),
        skinCodecTexel(x + 3.0, 0.0)
    );
    for (int k = 0; k < SKIN_CODEC_BASIS_COUNT; k++)
    {
        if (k < skinCodecRank)
        {
            float coeff = skinCodecCoefficients[k];
            float y = float(k) + 1.0;
            skinMat[0] += coeff * skinCodecTexel(x, y);
            skinMat[1] += coeff * skinCodecTexel(x + 1.0, y);
            skinMat[2] += coeff * skinCodecTexel(x + 2.0, y);
            skinMat[3] += coeff * skinCodecTexel(x + 3.0, y);
        }
    }
    return skinMat;
}

#endif

@end
