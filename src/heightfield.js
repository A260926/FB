// Procedural height fields for the relief-wall demo.
//
// Two original patterns are generated at 512 x 512 texels:
//   "steps" — three stone courses, each a staircase with three treads.
//   "ramp"  — three courses, each a linear ramp (alternating direction).
//
// Everything the GPU sees is generated here, and the CPU reference samplers
// read the very same 8-bit arrays with the same bilinear / UV-boundary
// rules, so picking and the debug pane can be compared 1:1 with the shader.

export const RES = 512;
export const HS = 0.18; // object-space depth of height = 1.0 (the wall is 1 x 1)
export const HMAX = 1.0;
export const RULE_CLAMP = 'clamp';
export const RULE_REPEAT = 'repeat';

const COURSES = 3;
// Height of each course top (normalized). The highest course is the back row
// and casts the longest shadows onto the lower ones.
export const COURSE_TOPS = [0.35, 0.66, 1.0];
const COURSE_GAP = 0.055; // mortar gap, as a fraction of a course
const U0 = 0.045;
const U1 = 0.955;
const TREADS = 3;

function hash2(x, y, seed = 0) {
  let h = (x * 374761393 + y * 668265263 + seed * 2246822519) >>> 0;
  h = ((h ^ (h >>> 13)) * 1274126177) >>> 0;
  h = (h ^ (h >>> 16)) >>> 0;
  return h / 4294967295;
}

function clamp01(x) {
  return x < 0 ? 0 : x > 1 ? 1 : x;
}

// Palette of fired-clay tones (values in [0,1], treated as sRGB by the shader).
const CLAY = [
  [0.72, 0.41, 0.29],
  [0.64, 0.35, 0.26],
  [0.79, 0.51, 0.36],
  [0.58, 0.33, 0.27],
  [0.70, 0.47, 0.33],
  [0.61, 0.31, 0.22],
];
const MORTAR = [0.34, 0.32, 0.29];

// Raw (continuous) height of the step pattern at normalized uv.
export function stepsHeight(u, v) {
  const fv = v * COURSES;
  const course = Math.floor(fv);
  if (course < 0 || course >= COURSES) return 0;
  const local = fv - course;
  if (local < COURSE_GAP || local > 1 - COURSE_GAP) return 0;
  if (u < U0 || u > U1) return 0;
  const t = (u - U0) / (U1 - U0);
  const tread = Math.min(TREADS - 1, Math.floor(t * TREADS));
  return COURSE_TOPS[course] * ((tread + 1) / TREADS);
}

// Raw (continuous) height of the ramp pattern at normalized uv.
// Alternating courses rise in opposite u directions and drop as a cliff.
export function rampHeight(u, v) {
  const fv = v * COURSES;
  const course = Math.floor(fv);
  if (course < 0 || course >= COURSES) return 0;
  const local = fv - course;
  if (local < COURSE_GAP || local > 1 - COURSE_GAP) return 0;
  if (u < U0 || u > U1) return 0;
  const t = (u - U0) / (U1 - U0);
  const up = course % 2 === 0;
  return COURSE_TOPS[course] * (up ? t : 1 - t);
}

export function patternHeightFn(kind) {
  if (kind === 'steps') return stepsHeight;
  if (kind === 'ramp') return rampHeight;
  throw new Error('unknown pattern ' + kind);
}

function albedoFor(kind, u, v, h, x, y) {
  const fv = v * COURSES;
  const course = Math.floor(fv);
  const local = fv - course;
  const t = (u - U0) / (U1 - U0);
  if (h <= 1e-6) return MORTAR;
  let idx;
  if (kind === 'steps') {
    const tread = Math.min(TREADS - 1, Math.floor(t * TREADS));
    idx = (course * TREADS + tread) % CLAY.length;
  } else {
    idx = course % CLAY.length;
  }
  const base = CLAY[idx];
  const grain = (hash2(x, y, course + 11) - 0.5) * 0.055;
  const shade = 0.94 + 0.06 * clamp01(local);
  return [
    clamp01(base[0] * shade + grain / 2 + 0.015),
    clamp01(base[1] * shade + grain * 0.8 + 0.008),
    clamp01(base[2] * shade + grain * 0.6),
  ];
}
// Build a pattern: heights (8-bit), albedo, and a tangent-space normal map
// baked with the same HS. The tangent frame of the normal map is
// T = +u, B = +v, N = +z (the object frame of the 1x1 wall).
export function buildPattern(kind, res = RES) {
  const heightFn = patternHeightFn(kind);
  const n = res;
  const heightF = new Float32Array(n * n);
  const height8 = new Uint8Array(n * n);
  const albedo8 = new Uint8Array(n * n * 4);
  const normal8 = new Uint8Array(n * n * 4);

  for (let y = 0; y < n; y++) {
    const v = (y + 0.5) / n;
    for (let x = 0; x < n; x++) {
      const u = (x + 0.5) / n;
      const h = clamp01(heightFn(u, v));
      const i = y * n + x;
      heightF[i] = h;
      height8[i] = Math.round(h * 255);
      const rgb = albedoFor(kind, u, v, h, x, y);
      albedo8[i * 4 + 0] = Math.round(rgb[0] * 255);
      albedo8[i * 4 + 1] = Math.round(rgb[1] * 255);
      albedo8[i * 4 + 2] = Math.round(rgb[2] * 255);
      albedo8[i * 4 + 3] = 255;
    }
  }

  // Central differences on the continuous height, one-sided at the borders.
  const du = 1 / n;
  for (let y = 0; y < n; y++) {
    for (let x = 0; x < n; x++) {
      const xm = Math.max(0, x - 1), xp = Math.min(n - 1, x + 1);
      const ym = Math.max(0, y - 1), yp = Math.min(n - 1, y + 1);
      const gu = (heightF[y * n + xp] - heightF[y * n + xm]) / ((xp - xm) * du);
      const gv = (heightF[yp * n + x] - heightF[ym * n + x]) / ((yp - ym) * du);
      let nx = -HS * gu, ny = -HS * gv, nz = 1;
      const len = Math.hypot(nx, ny, nz);
      nx /= len; ny /= len; nz /= len;
      const i = (y * n + x) * 4;
      normal8[i + 0] = Math.round((nx * 0.5 + 0.5) * 255);
      normal8[i + 1] = Math.round((ny * 0.5 + 0.5) * 255);
      normal8[i + 2] = Math.round((nz * 0.5 + 0.5) * 255);
      normal8[i + 3] = 255;
    }
  }

  return { kind, res: n, height8, heightF, albedo8, normal8 };
}

// Texture-space UV resolution. Used by BOTH ray paths (camera and light).
// - clamp  : coordinates outside [0,1] are pinned to the edge texel.
// - repeat : coordinates outside [0,1] wrap around.
export function resolveUv(uv, rule) {
  if (rule === RULE_REPEAT) {
    return [uv[0] - Math.floor(uv[0]), uv[1] - Math.floor(uv[1])];
  }
  return [clamp01(uv[0]), clamp01(uv[1])];
}

export function isOutsideUv(uv) {
  return uv[0] < 0 || uv[0] > 1 || uv[1] < 0 || uv[1] > 1;
}

// One texel index with the boundary rule applied.
function indexClamped(i, n, wrap) {
  if (wrap) {
    const m = i % n;
    return m < 0 ? m + n : m;
  }
  return i < 0 ? 0 : i >= n ? n - 1 : i;
}

// CPU mirror of hardware bilinear filtering over an 8-bit texture.
// With CLAMP_TO_EDGE the edge texel is repeated; with REPEAT indices wrap,
// matching GL's linear filtering including the seam blend.
function bilinearChannels(data, res, uv, channels, wrap) {
  const u = clamp01(uv[0]), v = clamp01(uv[1]);
  const px = u * res - 0.5;
  const py = v * res - 0.5;
  const x0 = Math.floor(px), y0 = Math.floor(py);
  const fx = px - x0, fy = py - y0;
  const xa = indexClamped(x0, res, wrap);
  const xb = indexClamped(x0 + 1, res, wrap);
  const ya = indexClamped(y0, res, wrap);
  const yb = indexClamped(y0 + 1, res, wrap);
  const out = new Array(channels);
  for (let c = 0; c < channels; c++) {
    const ia = (ya * res + xa) * 4 + c;
    const ib = (ya * res + xb) * 4 + c;
    const ic = (yb * res + xa) * 4 + c;
    const id = (yb * res + xb) * 4 + c;
    const top = data[ia] * (1 - fx) + data[ib] * fx;
    const bot = data[ic] * (1 - fx) + data[id] * fx;
    out[c] = (top * (1 - fy) + bot * fy) / 255;
  }
  return out;
}

function bilinearHeight(data, res, uv, wrap) {
  const u = clamp01(uv[0]), v = clamp01(uv[1]);
  const px = u * res - 0.5;
  const py = v * res - 0.5;
  const x0 = Math.floor(px), y0 = Math.floor(py);
  const fx = px - x0, fy = py - y0;
  const xa = indexClamped(x0, res, wrap);
  const xb = indexClamped(x0 + 1, res, wrap);
  const ya = indexClamped(y0, res, wrap);
  const yb = indexClamped(y0 + 1, res, wrap);
  const top = data[ya * res + xa] * (1 - fx) + data[ya * res + xb] * fx;
  const bot = data[yb * res + xa] * (1 - fx) + data[yb * res + xb] * fx;
  return (top * (1 - fy) + bot * fy) / 255;
}

// Sampler over the generated textures. The UV rule is baked in so that the
// primary and shadow rays cannot accidentally disagree about boundaries.
export function createTextureSampler(pattern, rule) {
  const wrap = rule === RULE_REPEAT;
  const { height8, albedo8, normal8, res } = pattern;
  return {
    rule,
    wrap,
    res,
    rawHeightAtUv(u, v) {
      return bilinearHeight(height8, res, resolveUv([u, v], rule), wrap);
    },
    heightAtUv(u, v) {
      return bilinearHeight(height8, res, resolveUv([u, v], rule), wrap);
    },
    heightAt(uv) {
      return bilinearHeight(height8, res, resolveUv(uv, rule), wrap);
    },
    albedoAt(uv) {
      return bilinearChannels(albedo8, res, resolveUv(uv, rule), 3, wrap);
    },
    normalAt(uv) {
      const n = bilinearChannels(normal8, res, resolveUv(uv, rule), 3, wrap);
      let nx = n[0] * 2 - 1, ny = n[1] * 2 - 1, nz = n[2] * 2 - 1;
      const len = Math.hypot(nx, ny, nz) || 1;
      return [nx / len, ny / len, nz / len];
    },
  };
}

// Analytic sampler for verification (no texture quantisation, but the same
// UV rule semantics).
export function createAnalyticSampler(fn, rule) {
  return {
    rule,
    heightAtUv(u, v) {
      const p = resolveUv([u, v], rule);
      return clamp01(fn(p[0], p[1]));
    },
    heightAt(uv) {
      const p = resolveUv(uv, rule);
      return clamp01(fn(p[0], p[1]));
    },
  };
}

export { clamp01, hash2, COURSES, COURSE_GAP, U0, U1, TREADS };

// Convenience bundle: textures + CPU samplers for one pattern / rule pair.
// The analytic sampler shares the exact same uv rule, so tests can separate
// marching errors from texture quantisation.
export function createPatternBundle(kind, rule, res = RES) {
  const texture = buildPattern(kind, res);
  return {
    ...texture,
    hs: HS,
    sampler: createTextureSampler(texture, rule),
    analytic: createAnalyticSampler(patternHeightFn(kind), rule),
  };
}

