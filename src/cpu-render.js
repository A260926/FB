// CPU mirror of the fragment shader, used ONLY for headless visual
// verification of the three panel modes. It is not used by the browser app.
//
// It follows src/glsl.js line for line: same ray marcher, same resolveUv rule,
// same scaled-frame normals and same lambert+spec formula. The browser
// renderer is the source of truth; this renderer exists so a PNG can be
// produced and inspected where WebGL is unavailable.

import { V3, DEG, cameraBasis, rayFromNdc } from './math.js';

// The shader treats the 8-bit albedo as-is (no sRGB decode) and writes the
// result straight to the canvas, so the CPU mirror does the same. This keeps
// the verification PNG comparable to the GPU image.

const AMBIENT = [0.115, 0.135, 0.175];
const LIGHT_COLOR = [1.0, 0.94, 0.84];
const VIEW_DEPTH_EPS = 1e-4;
const OCCL_EPS = 5e-5;

function clamp01(x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
function smoothstep(a, b, x) {
  const t = clamp01((x - a) / (b - a));
  return t * t * (3 - 2 * t);
}

function frame(scale) {
  const T = V3.norm([scale[0], 0, 0]);
  const B = V3.norm([0, scale[1], 0]);
  const N = V3.norm(V3.cross(T, B));
  return { T, B, N };
}

function tangentNormalToWorld(n, scale) {
  return V3.norm([n[0] / scale[0], n[1] / scale[1], n[2] / scale[2]]);
}

function reliefNormal(bundle, uv, scale, hs) {
  const texel = 1 / bundle.res;
  const s = bundle.sampler;
  const hx0 = s.heightAtUv(uv[0] - texel * 1.5, uv[1]);
  const hx1 = s.heightAtUv(uv[0] + texel * 1.5, uv[1]);
  const hy0 = s.heightAtUv(uv[0], uv[1] - texel * 1.5);
  const hy1 = s.heightAtUv(uv[0], uv[1] + texel * 1.5);
  const dhdu = (hx1 - hx0) / (3 * texel);
  const dhdv = (hy1 - hy0) / (3 * texel);
  return V3.norm([
    -scale[1] * scale[2] * hs * dhdu,
    -scale[0] * scale[2] * hs * dhdv,
    scale[0] * scale[1],
  ]);
}

// March a single pixel. Mirrors marchPrimary()/lightVisibility() in GLSL.
export function shadePixel({ bundle, scene, mode, uv0 }) {
  const scale = scene.scale;
  const hs = bundle.hs;
  const params = scene.params;
  const eye = scene.eye;

  const baseWorld = [(uv0[0] - 0.5) * scale[0], (uv0[1] - 0.5) * scale[1], 0];
  let hitUv = uv0.slice();
  let hitZ = 0;
  let hitFound = true;
  let vis = 1;
  let steps = 0;

  if (mode === 2) {
    const toEyeObj = [
      (eye[0] - baseWorld[0]) / scale[0],
      (eye[1] - baseWorld[1]) / scale[1],
      (eye[2] - baseWorld[2]) / scale[2],
    ];
    const zStart = Math.min(1, Math.max(0, toEyeObj[2] / hs));
    const guard = Math.max(toEyeObj[2], VIEW_DEPTH_EPS);
    const ratio = [hs * toEyeObj[0] / guard, hs * toEyeObj[1] / guard];
    const dAt = (z) => z - bundle.sampler.heightAtUv(uv0[0] + ratio[0] * z, uv0[1] + ratio[1] * z);

    let zPrev = zStart;
    let dPrev = dAt(zStart);
    hitFound = dPrev >= 0;
    if (hitFound) {
      for (let i = 1; i <= params.maxSteps; i++) {
        steps = i;
        let z = zStart - (zStart * i) / params.maxSteps;
        if (i === params.maxSteps || z <= 0) z = 0;
        const d = dAt(z);
        if (d < 0) {
          let hi = zPrev, lo = z, dHi = dPrev, dLo = d;
          if (dHi < 0) { const b = Math.min(lo, hi + 1e-6 * 4); if (b < lo) { hi = b; dHi = dAt(hi); } }
          if (dHi >= 0 && dLo < 0) {
            for (let k = 0; k < params.refineIters; k++) {
              const denom = dHi - dLo;
              let zm;
              if (denom > 1e-9) {
                zm = hi + (lo - hi) * (dHi / denom);
                if (zm <= lo || zm >= hi) zm = 0.5 * (hi + lo);
              } else {
                zm = 0.5 * (hi + lo);
              }
              const dm = dAt(zm);
              if (dm >= 0) { hi = zm; dHi = dm; } else { lo = zm; dLo = dm; }
              if (hi - lo <= 1e-6) break;
            }
          }
          hitZ = 0.5 * (hi + lo);
          hitUv = [uv0[0] + ratio[0] * hitZ, uv0[1] + ratio[1] * hitZ];
          break;
        }
        if (z <= 0) break;
        zPrev = z; dPrev = d;
      }
      const lightObj = scene.lightDirObj;
      if (scene.occlusionOn && lightObj[2] > 0) {
        const lz = Math.max(lightObj[2], VIEW_DEPTH_EPS);
        const lratio = [hs * lightObj[0] / lz, hs * lightObj[1] / lz];
        for (let i = 1; i <= params.shadowSteps; i++) {
          let z = hitZ + (1 - hitZ) * i / params.shadowSteps;
          if (i === params.shadowSteps || z >= 1) z = 1;
          const d = z - bundle.sampler.heightAtUv(hitUv[0] + lratio[0] * (z - hitZ), hitUv[1] + lratio[1] * (z - hitZ));
          if (d < -OCCL_EPS) { vis = 0; break; }
          if (z >= 1) break;
        }
      }
    }
  }

  const shadeUv = hitFound ? hitUv : uv0;
  let N;
  if (mode === 0) {
    N = frame(scale).N;
  } else if (mode === 1) {
    N = tangentNormalToWorld(bundle.sampler.normalAt(shadeUv), scale);
  } else {
    N = reliefNormal(bundle, shadeUv, scale, hs);
  }

  const albedo = bundle.sampler.albedoAt(shadeUv);
  // Shade the actual displaced point for the view vector (mirrors the shader).
  const shadeWorld = mode === 2 && hitFound
    ? [(hitUv[0] - 0.5) * scale[0], (hitUv[1] - 0.5) * scale[1], hitZ * hs * scale[2]]
    : baseWorld;
  const L = V3.norm(scene.lightDir);
  const Vdir = V3.norm([eye[0] - shadeWorld[0], eye[1] - shadeWorld[1], eye[2] - shadeWorld[2]]);
  const ndl = Math.max(V3.dot(N, L), 0);
  const lambert = ndl * 0.92 + 0.08;
  const H = V3.norm([L[0] + Vdir[0], L[1] + Vdir[1], L[2] + Vdir[2]]);
  const spec = Math.max(V3.dot(N, H), 0) ** 28 * 0.20 * smoothstep(0, 0.25, ndl);

  const color = [0, 1, 2].map((c) => clamp01(
    albedo[c] * AMBIENT[c] +
    (albedo[c] * LIGHT_COLOR[c] * lambert * 1.30 + LIGHT_COLOR[c] * spec) * vis
  ));

  return {
    rgb: color.map((c) => Math.round(c * 255)),
    hitFound,
    vis,
    hitUv,
    hitZ,
    steps,
  };
}

export function renderPanelCpu({ bundle, scene, mode, res, fovyDeg }) {
  const out = new Uint8Array(res * res * 3);
  const bg = scene.clearColor.map((c) => Math.round(c * 255));
  // Same camera and projection as the browser: a ray through each pixel is
  // intersected with the wall plane (world z = 0) and converted to uv. This
  // makes the preview show the same framing, background and non-uniform
  // scaling behaviour as the WebGL panels.
  const cam = cameraBasis(scene.eye, [0, 0, 0]);
  const fovy = fovyDeg * DEG;
  const aspect = 1;
  for (let py = 0; py < res; py++) {
    for (let px = 0; px < res; px++) {
      const ndcX = ((px + 0.5) / res) * 2 - 1;
      const ndcY = 1 - ((py + 0.5) / res) * 2; // image row 0 at the top
      const ray = rayFromNdc(cam, ndcX, ndcY, aspect, fovy);
      const i = (py * res + px) * 3;
      if (ray.dir[2] >= -1e-9) { out[i] = bg[0]; out[i + 1] = bg[1]; out[i + 2] = bg[2]; continue; }
      const t = -ray.origin[2] / ray.dir[2];
      const wx = ray.origin[0] + ray.dir[0] * t;
      const wy = ray.origin[1] + ray.dir[1] * t;
      const uv0 = [wx / scene.scale[0] + 0.5, wy / scene.scale[1] + 0.5];
      if (uv0[0] < 0 || uv0[0] > 1 || uv0[1] < 0 || uv0[1] > 1) {
        out[i] = bg[0]; out[i + 1] = bg[1]; out[i + 2] = bg[2];
        continue;
      }
      const pixel = shadePixel({ bundle, scene, mode, uv0 });
      out[i] = pixel.rgb[0]; out[i + 1] = pixel.rgb[1]; out[i + 2] = pixel.rgb[2];
    }
  }
  return out;
}
