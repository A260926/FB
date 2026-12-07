// Height-field ray marching shared by the CPU reference implementation
// (debug panel, tests, artifact rendering) and mirrored in the WebGL2
// fragment shader (src/glsl.js).
//
// Object space (the wall quad is x,y in [-0.5,0.5], z = 0):
//   uv0     : texture coordinate of the un-displaced surface point
//   z       : ray height, normalised by HS (height field units, 0..1)
//   h(u,v)  : sampled height field in the same normalised units
//   depth   : z - h  (positive above the surface)
//
// The camera ray is parameterised from the base plane toward the eye:
//   uv(z) = uv0 + z * HS * (V.xy / V.z)
// where V is the object-space vector surface -> eye (only V.xy / V.z is used,
// so the vector need not be normalised).  Marching z from the top of the
// relief volume down to zero visits the ray from the camera side inward, so
// the FIRST crossing is the visible intersection.
//
// Two deliberate guards:
//  * V.z is clamped away from zero ("observation depth").  Dividing by the
//    unguarded view depth is what makes naive parallax blow up at grazing
//    angles.
//  * The root refinement uses a bracketed secant step with an explicit
//    bisection fallback; it never divides by the (possibly zero) depth value,
//    only by a guarded depth DIFFERENCE.
// Step counts are always bounded by the caller-supplied maxima.

import { resolveUv, isOutsideUv } from './heightfield.js';

export const MARCH_DEFAULTS = Object.freeze({
  maxSteps: 64,
  refineIters: 16,
  shadowSteps: 40,
  zTol: 1e-6,
  // Denominator guard for V.z (observation depth) at grazing angles.
  viewDepthEps: 1e-4,
  // Minimum |depth difference| before a secant refinement step is trusted.
  rootDenomEps: 1e-9,
});

function merge(params) {
  return Object.assign({}, MARCH_DEFAULTS, params || {});
}

// Stable root finder inside the bracket [zAbove, zBelow] where
// depth(zAbove) >= 0 and depth(zBelow) < 0.  zAbove is the upper (larger z)
// end of the bracket.  Returns a rich record so the debug panel can report
// exactly how the refinement behaved.
export function refineRoot(zAbove, zBelow, depthAt, params = {}) {
  const p = merge(params);
  let hi = zAbove;
  let lo = zBelow;
  let dHi = depthAt(hi);
  let dLo = depthAt(lo);
  let iterations = 0;
  let secantSteps = 0;
  let bisectSteps = 0;
  const samples = p.recordTrace === false ? null : [];

  // Guarantee a valid bracket: if the upper end sits a tolerance below the
  // surface (the primary hit's residual is <= Z_TOL), raise it slightly
  // (toward the camera end) rather than dividing into an invalid bracket.
  // hi is the larger z, so raising means adding; it must stay strictly below
  // lo so the bracket remains non-degenerate.
  if (!(dHi >= 0)) {
    const bump = Math.max(p.zTol, 1e-9) * 4;
    const raised = Math.min(lo - bump, hi + bump);
    if (raised > hi) {
      hi = raised;
      dHi = depthAt(hi);
    }
  }

  if (!(dHi >= 0) || !(dLo < 0)) {
    // Degenerate bracket (numerical edge); report it instead of trusting it.
    const z = 0.5 * (hi + lo);
    return {
      z,
      iterations: 0,
      secantSteps: 0,
      bisectSteps: 0,
      residual: depthAt(z),
      bracket: [lo, hi],
      bracketWidth: hi - lo,
      samples,
      degenerate: true,
    };
  }

  for (let i = 0; i < p.refineIters; i++) {
    iterations++;
    const span = hi - lo;
    let zMid;
    let usedBisection = false;

    // Secant step. The denominator is the guarded DEPTH DIFFERENCE, never
    // the depth itself (which is ~0 exactly at a surface crossing).
    const denom = dHi - dLo;
    if (denom > p.rootDenomEps && denom > 1e-14) {
      const t = hi + (lo - hi) * (dHi / denom);
      if (t > lo && t < hi) {
        zMid = t;
        secantSteps++;
      } else {
        zMid = 0.5 * (hi + lo);
        usedBisection = true;
        bisectSteps++;
      }
    } else {
      zMid = 0.5 * (hi + lo);
      usedBisection = true;
      bisectSteps++;
    }

    const dMid = depthAt(zMid);
    if (samples) samples.push({ z: zMid, d: dMid, bisect: usedBisection });
    if (dMid >= 0) {
      hi = zMid;
      dHi = dMid;
    } else {
      lo = zMid;
      dLo = dMid;
    }
    if (hi - lo <= p.zTol) break;
  }

  const z = 0.5 * (hi + lo);
  return {
    z,
    iterations,
    secantSteps,
    bisectSteps,
    residual: depthAt(z),
    bracket: [lo, hi],
    bracketWidth: hi - lo,
    samples,
    degenerate: false,
  };
}

// Primary (view) ray / height-field intersection.
//
// uv0       [u,v] base texture coordinate (ray-plane intersection at z=0)
// viewDir   unit object-space direction surface -> eye (z component > 0,
//           i.e. the classic parallax "towards the camera" direction)
// hs        object-space height of height=1 (HS)
// sampler   {heightAtUv(u,v), heightAt(uv), rule}
// rayLength : maximum forward distance along the ray to march at this scale
export function primaryHit(opts) {
  const p = merge(opts.params);
  const { uv0, viewDir, hs, sampler } = opts;
  const rayLength = opts.rayLength == null ? hs : opts.rayLength;
  const zStart = opts.zStart == null ? 1 : Math.max(0, Math.min(1, opts.zStart));
  const record = p.recordTrace !== false;
  const trace = record ? [] : null;

  const vz = viewDir[2];
  // Guard the observation depth at grazing angles. vz > 0 when the camera is
  // in front of the wall; a tiny/negative vz is clamped to the safe floor.
  const vzGuard = Math.max(vz, p.viewDepthEps);
  const ratio = [rayLength * viewDir[0] / vzGuard, rayLength * viewDir[1] / vzGuard];

  const uvAt = (z) => [uv0[0] + ratio[0] * z, uv0[1] + ratio[1] * z];
  const heightAtUv = (u, v) => sampler.heightAtUv(u, v);
  const heightAtZ = (z) => heightAtUv(uv0[0] + ratio[0] * z, uv0[1] + ratio[1] * z);
  const depthAt = (z) => z - heightAtZ(z);

  if (record) trace.push({ z: zStart, uv: uvAt(zStart), h: heightAtZ(zStart), d: depthAt(zStart), kind: 'start' });
  let zPrev = zStart;
  const dStart = depthAt(zStart);
  let hit = null;
  let steps = 0;
  let degenerateStart = false;

  if (dStart < 0) {
    // The eye starts inside the relief volume. In this app the camera is
    // constrained above it, so this is only a numerical guard.
    degenerateStart = true;
    hit = {
      z: zStart,
      uvRaw: uvAt(zStart),
      uvResolved: resolveUv(uvAt(zStart), sampler.rule),
      outsideUv: isOutsideUv(uvAt(zStart)),
      height: sampler.heightAt(uvAt(zStart)),
      depthResidual: dStart,
      refine: { z: zStart, iterations: 0, secantSteps: 0, bisectSteps: 0, residual: dStart, bracket: [zStart, zStart], bracketWidth: 0, samples: null, degenerate: true },
    };
  }

  for (let i = 1; hit == null && i <= p.maxSteps; i++) {
    steps = i;
    let z = zStart - (zStart * i) / p.maxSteps;
    if (i === p.maxSteps || z <= 0) z = 0;
    const d = depthAt(z);
    if (record) trace.push({ z, uv: uvAt(z), h: heightAtZ(z), d, kind: d < 0 ? 'below' : 'above' });
    if (d < 0) {
      const refined = refineRoot(zPrev, z, depthAt, { ...p, recordTrace: record });
      if (record && refined.samples) {
        for (const s of refined.samples) {
          trace.push({ z: s.z, d: s.d, kind: 'refine', bisect: s.bisect, uv: uvAt(s.z), h: heightAtZ(s.z) });
        }
      }
      hit = {
        z: refined.z,
        uvRaw: uvAt(refined.z),
        uvResolved: resolveUv(uvAt(refined.z), sampler.rule),
        outsideUv: isOutsideUv(uvAt(refined.z)),
        height: sampler.heightAt(uvAt(refined.z)),
        depthResidual: refined.residual,
        refine: refined,
      };
      break;
    }
    if (z <= 0) break;
    zPrev = z;
  }

  return {
    hit,
    trace,
    steps,
    maxSteps: p.maxSteps,
    zStart,
    ratio,
    rayLength,
    viewDepthGuard: p.viewDepthEps,
    uv0,
    viewDir,
    sampler,
    degenerateStart,
    noHitFallback: hit == null,
  };
}

// Secondary (shadow) ray. It starts at the SAME intersection the view ray
// returned: same raw uv, same ray height, same height sample. Lighting and
// occlusion therefore cannot disagree about which texel they are on.
//
// lightDirObj : unit object-space direction surface -> light
// zTop        : height ceiling for the ray (1, or a larger value under scale)
export function shadowRay(opts) {
  const p = merge(opts.params);
  const { hit, lightDirObj, hs, sampler } = opts;
  const rayLength = opts.rayLength == null ? hs : opts.rayLength;
  const zTop = opts.zTop == null ? 1 : opts.zTop;
  const record = p.recordTrace !== false;
  const trace = record ? [] : null;

  const startUv = hit.uvRaw;
  const zHit = hit.z;
  const startHeight = sampler.heightAt(startUv);
  const base = {
    start: {
      uvRaw: startUv,
      uvResolved: resolveUv(startUv, sampler.rule),
      z: zHit,
      height: startHeight,
    },
    maxSteps: p.shadowSteps,
    blocked: false,
    skipped: null,
  };

  // A light direction travelling into the surface (below the local horizon)
  // yields no meaningful self-occlusion; the diffuse term is zero anyway.
  if (lightDirObj[2] <= 0) {
    if (record) trace.push({ z: zHit, uv: startUv, h: startHeight, d: 0, kind: 'start' });
    return { ...base, steps: 0, skipped: 'light-at-or-below-surface', trace, ratio: [0, 0], zTop };
  }

  const mzGuard = Math.max(lightDirObj[2], p.viewDepthEps);
  const ratio = [rayLength * lightDirObj[0] / mzGuard, rayLength * lightDirObj[1] / mzGuard];

  const uvAt = (z) => [startUv[0] + ratio[0] * (z - zHit), startUv[1] + ratio[1] * (z - zHit)];
  const heightAtUv = (u, v) => sampler.heightAtUv(u, v);
  const heightAtZ = (z) => heightAtUv(startUv[0] + ratio[0] * (z - zHit), startUv[1] + ratio[1] * (z - zHit));
  const depthAt = (z) => z - heightAtZ(z);

  // Start exactly on the intersection the view ray returned: same raw uv,
  // same ray height, same height sample. The first refinement bracket is
  // [zPrev, z] with zPrev == zHit, whose depth is the primary hit's residual
  // (|residual| <= Z_TOL); refineRoot nudges that end up if needed.
  const occlEps = 5e-5; // clear negative depth required before "blocked"
  let zPrev = zHit;
  if (record) trace.push({ z: zHit, uv: startUv, h: startHeight, d: 0, kind: 'start' });

  let blockedHit = null;
  let steps = 0;
  const zSpan = Math.max(0, zTop - zHit);

  for (let i = 1; blockedHit == null && i <= p.shadowSteps; i++) {
    steps = i;
    let z = zHit + (zSpan * i) / p.shadowSteps;
    if (i === p.shadowSteps || z >= zTop) z = zTop;
    const d = depthAt(z);
    const clearlyBelow = d < -occlEps;
    if (record) trace.push({ z, uv: uvAt(z), h: heightAtZ(z), d, kind: clearlyBelow ? 'below' : 'above' });
    if (clearlyBelow) {
      const refined = refineRoot(zPrev, z, depthAt, { ...p, recordTrace: record });
      if (record && refined.samples) {
        for (const s of refined.samples) {
          trace.push({ z: s.z, d: s.d, kind: 'refine', bisect: s.bisect, uv: uvAt(s.z), h: heightAtZ(s.z) });
        }
      }
      blockedHit = {
        z: refined.z,
        uvRaw: uvAt(refined.z),
        uvResolved: resolveUv(uvAt(refined.z), sampler.rule),
        outsideUv: isOutsideUv(uvAt(refined.z)),
        height: sampler.heightAt(uvAt(refined.z)),
        depthResidual: refined.residual,
        refine: refined,
      };
      break;
    }
    if (z >= zTop) break;
    zPrev = z;
  }

  return {
    ...base,
    blocked: blockedHit != null,
    blockedAt: blockedHit,
    steps,
    ratio,
    trace,
    zTop,
  };
}

export function tracePixelRay({ uv0, viewDirObj, lightDirObj, hs, sampler, rayLength, zStart, params }) {
  const p = merge(params);
  const primary = primaryHit({ uv0, viewDir: viewDirObj, hs, sampler, rayLength, zStart, params: p });
  // The shadow ray starts from the primary intersection's raw uv and its
  // ray height. Nothing else about the camera is carried over.
  const shadow = primary.hit
    ? shadowRay({ hit: primary.hit, lightDirObj, hs, sampler, rayLength, params: p })
    : null;
  return { primary, shadow, params: p };
}

// Object/world positions of a hit, used by tests and the debug pane.
export function hitPointObject(hit, hs) {
  return [hit.uvRaw[0] - 0.5, hit.uvRaw[1] - 0.5, hit.z * hs];
}
