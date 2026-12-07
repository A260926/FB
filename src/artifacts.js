// Recorded artifact data: the analytic-ramp numerical table and the stair
// self-occlusion map. Both are deterministic functions of the same marcher
// that runs in the shader, and both are committed under artifacts/ and
// re-derived by tools/record-artifacts.mjs and the test suite.

import { createPatternBundle, RES } from './heightfield.js';
import { tracePixelRay } from './parallax.js';
import { V3 } from './math.js';
import { rampClosedForm, rampAnalyticSampler, RAMP_SLOPE, RAMP_HS } from './analytic-ramp.js';
export const ARTIFACT_VERSION = 1;

// -----------------------------------------------------------------------
// 1. Analytic ramp numerical table.
//
// For each row the expected values come from the closed form and the
// "marched" values come from the production ray marcher driving the SAME
// analytic ramp (no texture quantisation), so this isolates march + refine
// error from filtering error.
// -----------------------------------------------------------------------
export function buildRampComparison() {
  // Tight refinement so that the comparison isolates marching behaviour:
  // the residual is what remains after a bounded number of stable steps.
  const params = { maxSteps: 96, refineIters: 40, zTol: 1e-9, recordTrace: false };
  const rows = [];
  const elevations = [15, 30, 45, 60, 72, 84, 88];
  const azimuths = [0, 18, 35, 52];
  const cases = [
    { u0: 0.12, v0: 0.50 },
    { u0: 0.34, v0: 0.28 },
    { u0: 0.56, v0: 0.72 },
    { u0: 0.78, v0: 0.45 },
  ];
  for (const elev of elevations) {
    for (const azim of azimuths) {
      for (const c of cases) {
        const e = (elev * Math.PI) / 180;
        const a = (azim * Math.PI) / 180;
        // Surface point -> eye, object frame (z > 0 in front of the wall).
        const viewDir = V3.norm([Math.sin(a) * Math.cos(e), Math.sin(e), Math.cos(a) * Math.cos(e)]);
        const exact = rampClosedForm(c.u0, c.v0, viewDir);
        // Only rows whose analytic hit stays inside the height texture are
        // meaningful: the ramp height is clamped outside [0,1] in u.
        if (!exact || exact.u < 0.01 || exact.u > 0.99 || exact.z < 0) continue;
        const sampler = rampAnalyticSampler('clamp');
        const traced = tracePixelRay({
          uv0: [c.u0, c.v0],
          viewDirObj: viewDir,
          lightDirObj: [0, 0, 1],
          hs: RAMP_HS,
          sampler,
          rayLength: RAMP_HS,
          params,
        });
        const hit = traced.primary.hit;
        rows.push({
          elevationDeg: elev,
          azimuthDeg: azim,
          u0: c.u0,
          v0: c.v0,
          k: exact.k,
          expected: { u: round(exact.u, 9), v: round(exact.v, 9), z: round(exact.z, 9) },
          marched: hit ? { u: round(hit.uvRaw[0], 9), v: round(hit.uvRaw[1], 9), z: round(hit.z, 9) } : null,
          absErrorU: hit ? Math.abs(hit.uvRaw[0] - exact.u) : null,
          absErrorV: hit ? Math.abs(hit.uvRaw[1] - exact.v) : null,
          absErrorZ: hit ? Math.abs(hit.z - exact.z) : null,
          depthResidual: hit ? Math.abs(hit.depthResidual) : null,
          steps: traced.primary.steps,
        });
      }
    }
  }
  const finite = (x) => (Number.isFinite(x) ? x : Infinity);
  const maxErrorU = Math.max(...rows.map((r) => finite(r.absErrorU)));
  const maxErrorV = Math.max(...rows.map((r) => finite(r.absErrorV)));
  const maxErrorZ = Math.max(...rows.map((r) => finite(r.absErrorZ)));
  const maxResidual = Math.max(...rows.map((r) => finite(r.depthResidual)));
  return {
    kind: 'analytic-ramp-table',
    version: ARTIFACT_VERSION,
    slope: RAMP_SLOPE,
    hs: RAMP_HS,
    formula: 'k = slope*HS*Vx/Vz; z = slope*u0/(1-k); u = u0 + z*HS*Vx/Vz',
    tolerance: 1e-6,
    rowCount: rows.length,
    maxErrorU,
    maxErrorV,
    maxErrorZ,
    maxResidual,
    pass: rows.length > 0 && maxErrorU < 1e-6 && maxErrorZ < 1e-6 && maxErrorV < 1e-6,
    rows,
  };
}

// -----------------------------------------------------------------------
// 2. Stair self-occlusion map.
//
// For every pixel the CPU marcher traces the primary ray, then the secondary
// ray from the SAME intersection. White = visible, dark = self-occluded,
// grey = no hit or off the quad.
// -----------------------------------------------------------------------
export const OCCLUSION_MAP_RES = 96;

export function buildOcclusionMap(config = {}) {
  const {
    kind = 'steps',
    camera = { azimuthDeg: 0, elevationDeg: 22, distance: 1.9, fovyDeg: 34 },
    light = { azimuthDeg: 52, elevationDeg: 20 },
    scale = [1, 1, 1],
    rule = 'clamp',
    params = { maxSteps: 64, refineIters: 12, shadowSteps: 40, recordTrace: false },
    res = OCCLUSION_MAP_RES,
  } = config;

  const bundle = createPatternBundle(kind, rule, RES);
  const hs = bundle.hs;
  const sampler = bundle.sampler;

  // Camera basis identical to src/pick.js / src/math.js.
  const az = (camera.azimuthDeg * Math.PI) / 180;
  const el = (camera.elevationDeg * Math.PI) / 180;
  const target = [0, 0, 0];
  const eye = [
    target[0] + camera.distance * Math.sin(az) * Math.cos(el),
    target[1] + camera.distance * Math.sin(el),
    target[2] + camera.distance * Math.cos(az) * Math.cos(el),
  ];
  const forward = V3.norm(V3.sub(target, eye));
  let right = V3.norm(V3.cross(forward, [0, 1, 0]));
  const camUp = V3.cross(right, forward);
  const fovy = (camera.fovyDeg * Math.PI) / 180;
  const tanY = Math.tan(fovy / 2);
  const aspect = 1;

  const la = (light.azimuthDeg * Math.PI) / 180;
  const le = (light.elevationDeg * Math.PI) / 180;
  const lightWorld = [Math.sin(la) * Math.cos(le), Math.sin(le), Math.cos(la) * Math.cos(le)];

  const cells = new Uint8Array(res * res);
  let hitCount = 0;
  let occludedCount = 0;
  let offQuad = 0;

  for (let py = 0; py < res; py++) {
    for (let px = 0; px < res; px++) {
      const ndcX = ((px + 0.5) / res) * 2 - 1;
      const ndcY = 1 - ((py + 0.5) / res) * 2;
      const d = V3.norm([
        forward[0] + right[0] * ndcX * tanY * aspect + camUp[0] * ndcY * tanY,
        forward[1] + right[1] * ndcX * tanY * aspect + camUp[1] * ndcY * tanY,
        forward[2] + right[2] * ndcX * tanY * aspect + camUp[2] * ndcY * tanY,
      ]);
      if (Math.abs(d[2]) < 1e-9) { cells[py * res + px] = 128; continue; }
      const t = -eye[2] / d[2];
      if (t <= 0) { cells[py * res + px] = 128; continue; }
      const baseUv = [eye[0] + d[0] * t + 0.5, eye[1] + d[1] * t + 0.5];
      if (baseUv[0] < 0 || baseUv[0] > 1 || baseUv[1] < 0 || baseUv[1] > 1) {
        cells[py * res + px] = 64;
        offQuad++;
        continue;
      }

      // Same object-frame vectors the shader forms (unnormalised; only xy/z
      // ratios are used).
      const viewDirObj = [
        (eye[0] - (baseUv[0] - 0.5) * scale[0]) / scale[0],
        (eye[1] - (baseUv[1] - 0.5) * scale[1]) / scale[1],
        (eye[2] - 0) / scale[2],
      ];
      const lightObj = [lightWorld[0] / scale[0], lightWorld[1] / scale[1], lightWorld[2] / scale[2]];

      const traced = tracePixelRay({
        uv0: baseUv,
        viewDirObj,
        lightDirObj: lightObj,
        hs,
        sampler,
        rayLength: hs,
        params,
      });
      if (!traced.primary.hit) { cells[py * res + px] = 128; continue; }
      hitCount++;
      if (traced.shadow.blocked) {
        occludedCount++;
        cells[py * res + px] = 24;
      } else {
        cells[py * res + px] = 235;
      }
    }
  }

  return {
    kind: 'stair-occlusion-map',
    version: ARTIFACT_VERSION,
    config: { kind, camera, light, scale, rule },
    res,
    cells,
    stats: {
      hitCount,
      occludedCount,
      offQuad,
      occludedFraction: hitCount ? occludedCount / hitCount : 0,
    },
  };
}

export function round(x, n) {
  const f = Math.pow(10, n);
  return Math.round(x * f) / f;
}
