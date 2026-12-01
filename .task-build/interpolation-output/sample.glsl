#version 400
vec3 matrix_row0(mat3 m, int i) { return vec3( m[0][i], m[1][i], m[2][i] ); }
vec4 matrix_row0(mat4 m, int i) { return vec4( m[0][i], m[1][i], m[2][i], m[3][i] ); }
vec2  m_scalar_swizzle20(float x) { return  vec2(x, x); }
ivec2 m_scalar_swizzle20(int   x) { return ivec2(x, x); }
vec3  m_scalar_swizzle30(float x) { return  vec3(x, x, x); }
ivec3 m_scalar_swizzle30(int   x) { return ivec3(x, x, x); }
vec4  m_scalar_swizzle40(float x) { return  vec4(x, x, x, x); }
ivec4 m_scalar_swizzle40(int   x) { return ivec4(x, x, x, x); }
uvec2 m_scalar_swizzle20(uint  x) { return uvec2(x, x); }
uvec3 m_scalar_swizzle30(uint  x) { return uvec3(x, x, x); }
uvec4 m_scalar_swizzle40(uint  x) { return uvec4(x, x, x, x); }
vec2 bvecTernary0(bvec2 cond, vec2 trueExpr, vec2 falseExpr) { vec2 ret; ret.x = cond.x ? trueExpr.x : falseExpr.x; ret.y = cond.y ? trueExpr.y : falseExpr.y; return ret; }
vec3 bvecTernary0(bvec3 cond, vec3 trueExpr, vec3 falseExpr) { vec3 ret; ret.x = cond.x ? trueExpr.x : falseExpr.x; ret.y = cond.y ? trueExpr.y : falseExpr.y; ret.z = cond.z ? trueExpr.z : falseExpr.z; return ret; }
vec4 bvecTernary0(bvec4 cond, vec4 trueExpr, vec4 falseExpr) { vec4 ret; ret.x = cond.x ? trueExpr.x : falseExpr.x; ret.y = cond.y ? trueExpr.y : falseExpr.y; ret.z = cond.z ? trueExpr.z : falseExpr.z; ret.w = cond.w ? trueExpr.w : falseExpr.w; return ret; }
in vec4 frag_TEXCOORD0;
in vec2 frag_TEXCOORD1;
out vec4 rast_FragData[1];
#line 2
uint ri_DynamicSample_1(uint seed) {
    return seed;
}
#line 2
uint ri_DynamicSample_3(uint seed) {
    return seed;
}
#line 6
vec2 ri_ReadAtSample_0(vec2 uv, uint sampleIndex) {
    return interpolateAtSample(frag_TEXCOORD0, int (sampleIndex)).xy;
}
#line 6
vec2 ri_ReadAtSample_2(vec2 uv, uint sampleIndex) {
    return interpolateAtSample(frag_TEXCOORD1, int (sampleIndex)).yx;
}
#line 10
vec4 Material(vec4 uv0, vec2 uv1, uint sampleIndex) {
    vec2 a = ri_ReadAtSample_0((uv0).xy, ri_DynamicSample_1(sampleIndex));
    vec2 b = ri_ReadAtSample_2((uv1).yx, ri_DynamicSample_3((sampleIndex + uint(1))));
    return vec4(((a).x + (b).x), ((a).y + (b).y), 0.500000, 1.000000);
}
void main() {
    vec4 uv0;
    uv0 = frag_TEXCOORD0;
    vec2 uv1;
    uv1 = frag_TEXCOORD1;
    uint sampleIndex;
    vec4 result = Material(uv0, uv1, sampleIndex);
    rast_FragData[0] = result;
}
