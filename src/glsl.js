// WebGL2 (GLSL ES 3.00) shaders.
//
// The fragment shader mirrors src/parallax.js one-to-one so that the frozen
// pixel trace obtained on the CPU is the same computation the GPU performs.
// In particular:
//
//   * the primary ray is marched in object space: h from the top of the relief
//     volume down to the base plane, first crossing wins;
//   * uv offsets come from the object-space camera direction (base point ->
//     eye, positive z), never from a screen-space vector;
//   * the observation depth (z component of that direction) is clamped by
//     VIEW_DEPTH_EPS, so grazing view rays remain finite;
//   * the root refinement is a bracketed secant with a bisection fallback; it
//     divides by a guarded DEPTH DIFFERENCE, never by the depth itself;
//   * lighting samples albedo and the normal at the SAME hit uv the shadow ray
//     starts from. There is no separate "original uv" in the shadow path;
//   * both ray paths call resolveUv() with the same rule before sampling, so
//     clamp and repeat cannot diverge between the colour and shadow samples.
//
// Non-uniform scale:
//   object point (u,v,h) -> world (sx*u, sy*v, sz*HS*h)
//   camera direction is re-expressed in object space by dividing by the
//   scale (uWorldToObj). Direction ratios are unchanged in the uv sense, and
//   normals are rebuilt from the *world* tangents (sx,0,0) and (0,sy,0), so
//   the relief stays attached to the stretched surface.

export const VERT = `#version 300 es
precision highp float;
layout(location = 0) in vec2 aObjXY;
uniform mat4 uViewProj;
uniform vec3 uScale;
out vec2 vUv;
out vec3 vWorldPos;
void main() {
  vUv = aObjXY + vec2(0.5);
  vWorldPos = vec3(aObjXY.x * uScale.x, aObjXY.y * uScale.y, 0.0);
  gl_Position = uViewProj * vec4(vWorldPos, 1.0);
}
`;

export const FRAG = `#version 300 es
precision highp float;
precision highp int;

in vec2 vUv;
in vec3 vWorldPos;
out vec4 fragColor;

uniform sampler2D uHeight;
uniform sampler2D uAlbedo;
uniform sampler2D uNormal;

uniform vec3 uScale;          // world scale of the wall (sx, sy, sz)
uniform vec3 uWorldToObj;     // 1 / uScale, used only for directions
uniform vec3 uCamWorld;
uniform vec3 uLightDirWorld;
uniform vec3 uLightColor;

uniform int uMode;            // 0 flat, 1 normal map, 2 parallax
uniform int uRule;            // 0 clamp, 1 repeat
uniform int uMaxSteps;
uniform int uRefineIters;
uniform int uShadowSteps;
uniform float uHeightScale;   // object depth of height = 1 (HS)
uniform float uTexel;         // 1 / height texture resolution
uniform int uOcclusionOn;
uniform int uHighlightOcclusion;

const float VIEW_DEPTH_EPS = 1e-4;
const float ROOT_DENOM_EPS = 1e-9;
const float Z_TOL = 1e-6;
const float OCCL_EPS = 5e-5;
const int MARCH_MAX = 128;
const int REFINE_MAX = 32;
const int SHADOW_MAX = 128;

vec2 resolveUv(vec2 uv) {
  if (uRule == 1) return uv - floor(uv);
  return clamp(uv, 0.0, 1.0);
}

float heightAt(vec2 uv) {
  return textureLod(uHeight, resolveUv(uv), 0.0).r;
}

vec3 albedoAt(vec2 uv) {
  return textureLod(uAlbedo, resolveUv(uv), 0.0).rgb;
}

// ---- scaled tangent basis ------------------------------------------------
vec3 worldTangent() { return normalize(vec3(uScale.x, 0.0, 0.0)); }
vec3 worldBitangent() { return normalize(vec3(0.0, uScale.y, 0.0)); }
vec3 worldFaceNormal() { return normalize(cross(worldTangent(), worldBitangent())); }

vec3 tangentNormalToWorld(vec3 nObj) {
  // Inverse-transpose of the diagonal scale: (nx/sx, ny/sy, nz/sz).
  return normalize(nObj / uScale);
}

// Derivative normal in world space for the displaced surface.
//   p(u,v) = (sx*u, sy*v, sz*HS*h(u,v))
//   n      = cross(dp/du, dp/dv)
//          = (-sy*sz*HS*dhdu, -sx*sz*HS*dhdv, sx*sy)
vec3 reliefNormal(vec2 uv) {
  float hx0 = heightAt(uv - vec2(uTexel * 1.5, 0.0));
  float hx1 = heightAt(uv + vec2(uTexel * 1.5, 0.0));
  float hy0 = heightAt(uv - vec2(0.0, uTexel * 1.5));
  float hy1 = heightAt(uv + vec2(0.0, uTexel * 1.5));
  float dhdu = (hx1 - hx0) / (3.0 * uTexel);
  float dhdv = (hy1 - hy0) / (3.0 * uTexel);
  vec3 nW = vec3(
    -uScale.y * uScale.z * uHeightScale * dhdu,
    -uScale.x * uScale.z * uHeightScale * dhdv,
     uScale.x * uScale.y
  );
  return normalize(nW);
}

float depthAt(vec2 uv0, vec2 ratio, float z) {
  return z - heightAt(uv0 + ratio * z);
}

// ---- primary ray ---------------------------------------------------------
// Bracketed secant refinement with bisection fallback. Divides by a guarded
// depth DIFFERENCE; never by depth itself. zAbove is the upper (larger z)
// bracket end, so hi = zAbove and lo = zBelow.
void refineRoot(vec2 uv0, vec2 ratio, float zAbove, float zBelow, out float zRoot, out float residual) {
  float hi = zAbove;
  float lo = zBelow;
  float dHi = depthAt(uv0, ratio, hi);
  float dLo = depthAt(uv0, ratio, lo);
  // The primary hit can leave a residual within Z_TOL below the surface; raise
  // the upper bracket end slightly rather than feeding a non-positive end into
  // the secant. hi is the larger z, so raising means adding; keep it strictly
  // below lo.
  if (dHi < 0.0) {
    float raised = min(lo - Z_TOL * 4.0, hi + Z_TOL * 4.0);
    if (raised > hi) { hi = raised; dHi = depthAt(uv0, ratio, hi); }
  }
  // An invalid bracket is reported by returning the midpoint rather than
  // iterating on the wrong side of the surface.
  if (dHi < 0.0 || dLo >= 0.0) {
    zRoot = 0.5 * (hi + lo);
    residual = depthAt(uv0, ratio, zRoot);
    return;
  }
  for (int i = 0; i < REFINE_MAX; i++) {
    if (i >= uRefineIters) break;
    float denom = dHi - dLo;
    float zm;
    if (denom > ROOT_DENOM_EPS) {
      zm = hi + (lo - hi) * (dHi / denom);
      if (zm <= lo || zm >= hi) zm = 0.5 * (hi + lo);
    } else {
      zm = 0.5 * (hi + lo);
    }
    float dm = depthAt(uv0, ratio, zm);
    if (dm >= 0.0) { hi = zm; dHi = dm; } else { lo = zm; dLo = dm; }
    if (hi - lo <= Z_TOL) break;
  }
  zRoot = 0.5 * (hi + lo);
  residual = depthAt(uv0, ratio, zRoot);
}

bool marchPrimary(vec2 uv0, vec2 ratio, float zStart, out vec2 outUv, out float outZ, out float outResidual, out int outSteps) {
  float dStart = depthAt(uv0, ratio, zStart);
  outSteps = 0;
  if (dStart < 0.0) {
    outUv = uv0 + ratio * zStart;
    outZ = zStart;
    outResidual = dStart;
    return true;
  }
  float zPrev = zStart;
  for (int i = 1; i <= MARCH_MAX; i++) {
    if (i > uMaxSteps) break;
    outSteps = i;
    float z = zStart - (zStart * float(i)) / float(uMaxSteps);
    if (i == uMaxSteps || z <= 0.0) z = 0.0;
    float d = depthAt(uv0, ratio, z);
    if (d < 0.0) {
      float zr;
      float res;
      refineRoot(uv0, ratio, zPrev, z, zr, res);
      outUv = uv0 + ratio * zr;
      outZ = zr;
      outResidual = res;
      return true;
    }
    if (z <= 0.0) break;
    zPrev = z;
  }
  outUv = uv0;
  outZ = 0.0;
  outResidual = dStart;
  return false;
}

// Secondary ray from the exact primary hit: same raw uv, same height sample,
// same resolveUv rule. Returns visibility (1 = lit, 0 = self-occluded).
float lightVisibility(vec2 startUv, float zHit, vec3 lightObj) {
  if (lightObj.z <= 0.0) return 1.0;
  float lz = max(lightObj.z, VIEW_DEPTH_EPS);
  vec2 ratio = uHeightScale * lightObj.xy / lz;
  float zTop = 1.0;
  float zSpan = max(0.0, zTop - zHit);
  for (int i = 1; i <= SHADOW_MAX; i++) {
    if (i > uShadowSteps) break;
    float z = zHit + zSpan * float(i) / float(uShadowSteps);
    if (i == uShadowSteps || z >= zTop) z = zTop;
    float d = z - heightAt(startUv + ratio * (z - zHit));
    if (d < -OCCL_EPS) return 0.0;
    if (z >= zTop) break;
  }
  return 1.0;
}

void main() {
  vec2 baseUv = vUv;
  vec2 hitUv = baseUv;
  float hitZ = 0.0;
  int steps = 0;
  bool hitFound = true;
  float vis = 1.0;

  if (uMode == 2) {
    // Base point -> camera, expressed in the object frame (divide by scale).
    vec3 toEyeObj = (uCamWorld - vWorldPos) * uWorldToObj;
    float zStart = clamp(toEyeObj.z / uHeightScale, 0.0, 1.0);
    vec2 ratio = uHeightScale * toEyeObj.xy / max(toEyeObj.z, VIEW_DEPTH_EPS);
    float residual;
    hitFound = marchPrimary(baseUv, ratio, zStart, hitUv, hitZ, residual, steps);

    // Shadow ray starts at exactly this intersection.
    vec3 lightObj = uLightDirWorld * uWorldToObj;
    if (uOcclusionOn == 1) {
      vis = lightVisibility(hitUv, hitZ, lightObj);
    }
  }

  vec2 shadeUv = hitFound ? hitUv : baseUv;

  vec3 N;
  if (uMode == 0) {
    N = worldFaceNormal();
  } else if (uMode == 1) {
    vec3 nObj = textureLod(uNormal, resolveUv(shadeUv), 0.0).xyz * 2.0 - 1.0;
    float len = length(nObj);
    if (len < 1e-6) nObj = vec3(0.0, 0.0, 1.0); else nObj /= len;
    N = tangentNormalToWorld(nObj);
  } else {
    N = reliefNormal(shadeUv);
  }

  vec3 albedo = albedoAt(shadeUv);
  // The shaded surface point: the same intersection the shadow ray started
  // from. Lighting uses this displaced position, not the base quad point, so
  // the specular view direction is consistent with the visible relief.
  vec3 shadeWorld;
  if (uMode == 2 && hitFound) {
    shadeWorld = vec3((hitUv.x - 0.5) * uScale.x, (hitUv.y - 0.5) * uScale.y, hitZ * uHeightScale * uScale.z);
  } else {
    shadeWorld = vWorldPos;
  }
  vec3 L = normalize(uLightDirWorld);
  vec3 V = normalize(uCamWorld - shadeWorld);
  float ndl = max(dot(N, L), 0.0);
  float lambert = ndl * 0.92 + 0.08;
  float spec = pow(max(dot(N, normalize(L + V)), 0.0), 28.0) * 0.20 * smoothstep(0.0, 0.25, ndl);

  vec3 ambient = albedo * vec3(0.115, 0.135, 0.175);
  vec3 direct = albedo * uLightColor * lambert * 1.30 + uLightColor * spec;
  vec3 color = ambient + direct * vis;

  if (uMode == 2 && uHighlightOcclusion == 1 && vis < 0.5) {
    color = mix(color, vec3(0.95, 0.10, 0.48), 0.28);
  }

  fragColor = vec4(clamp(color, 0.0, 1.0), 1.0);
}
`;
