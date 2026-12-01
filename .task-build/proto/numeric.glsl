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
in vec4 frag_TEXCOORD1;
out vec4 rast_FragData[1];
#line 2
uniform uint g_bumpCount = uint (0);
uniform int g_branchA = 0;
uniform int g_branchB = 0;
uniform uint g_runSample = uint (0);
uint ri_bumpSample_0(uint x) {
#line 6
    (g_bumpCount += uint (1));
#line 6
    return x;
}
#line 6
uint ri_bumpSample_1(uint x) {
#line 6
    (g_bumpCount += uint (1));
#line 6
    return x;
}
#line 6
uint ri_bumpSample_4(uint x) {
#line 6
    (g_bumpCount += uint (1));
#line 6
    return x;
}
#line 7
vec2 ri_readSample_2(vec2 uv, uint s) {
    return interpolateAtSample(frag_TEXCOORD0, int (s)).xy;
}
#line 7
vec2 ri_readSample_3(vec2 uv, uint s) {
    return interpolateAtSample(frag_TEXCOORD1, int (s)).yx;
}
vec4 shade(vec4 uv0, vec4 uv1) {
    uint s0 = ri_bumpSample_0(g_runSample);
    uint s1 = ri_bumpSample_1(g_runSample);
    vec2 a = ri_readSample_2((uv0).xy, s0);
    vec2 b = ri_readSample_3((uv1).yx, s1);
    if (((a).x > float (1.100000))) {
#line 15
        (g_branchA += 1);
    }
#line 16
    if ((((a).y > float (1.500000)) && (ri_bumpSample_4(uint(3)) > uint(0)))) {
#line 16
        (g_branchB += 1);
    }
#line 17
    return vec4((a).x, (a).y, (b).x, (b).y);
}
void main() {
    vec4 uv0;
    uv0 = frag_TEXCOORD0;
    vec4 uv1;
    uv1 = frag_TEXCOORD1;
    vec4 result = shade(uv0, uv1);
    rast_FragData[0] = result;
}
