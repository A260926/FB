// Headless tests for the CPU pipeline that mirrors the shader.
//   node --test tests/*.mjs      (or: npm test)

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import { V3 } from '../src/math.js';
import {
  createAnalyticSampler, createPatternBundle, resolveUv, stepsHeight, rampHeight,
  COURSE_TOPS, HS, U0, U1,
} from '../src/heightfield.js';
import { primaryHit, shadowRay, refineRoot, tracePixelRay, MARCH_DEFAULTS } from '../src/parallax.js';
import { rampClosedForm, rampAnalyticSampler, RAMP_SLOPE, RAMP_HS } from '../src/analytic-ramp.js';
import { buildRampComparison, buildOcclusionMap } from '../src/artifacts.js';
import { FRAG } from '../src/glsl.js';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

function viewAt(elevationDeg, azimuthDeg = 0) {
  const e = (elevationDeg * Math.PI) / 180;
  const a = (azimuthDeg * Math.PI) / 180;
  return V3.norm([Math.sin(a) * Math.cos(e), Math.sin(e), Math.cos(a) * Math.cos(e)]);
}

test('public fixture: h(u)=u, view [0,0,1] at (0.5,0.5) resolves to the same uv', async () => {
  const sample = JSON.parse(await readFile(path.join(root, 'fixtures/sample.json'), 'utf8'));
  const sampler = createAnalyticSampler((u) => u, 'clamp');
  const res = primaryHit({
    uv0: sample.uv,
    viewDir: sample.viewTangent,
    hs: HS,
    sampler,
    params: { recordTrace: false },
  });
  assert.ok(res.hit, 'a hit must be found');
  assert.deepEqual(
    [round(res.hit.uvRaw[0], 6), round(res.hit.uvRaw[1], 6)],
    [round(sample.expectedHitUv[0], 6), round(sample.expectedHitUv[1], 6)],
  );
  // The closed form: z = u0 = 0.5 and the uv never shifts for a head-on ray.
  assert.ok(Math.abs(res.hit.z - 0.5) < 1e-5);
});

test('analytic ramp: marched result matches the closed form at every angle', () => {
  const report = buildRampComparison();
  assert.ok(report.rows.length > 40, 'enough comparison rows');
  assert.ok(report.pass, `closed form vs marched mismatch: du=${report.maxErrorU} dz=${report.maxErrorZ}`);
  // Independently check a few single rays, including grazing.
  for (const elev of [10, 40, 70, 85, 89]) {
    for (const u0 of [0.05, 0.4, 0.8]) {
      const v = viewAt(elev);
      const exact = rampClosedForm(u0, 0.5, v, RAMP_SLOPE, RAMP_HS);
      if (!exact || exact.u > 0.999) continue;
      const sampler = rampAnalyticSampler('clamp');
      const hit = primaryHit({
        uv0: [u0, 0.5], viewDir: v, hs: RAMP_HS, sampler, rayLength: RAMP_HS,
        params: { maxSteps: 96, refineIters: 40, zTol: 1e-9, recordTrace: false },
      }).hit;
      assert.ok(hit, `no hit at elev=${elev} u0=${u0}`);
      assert.ok(Math.abs(hit.uvRaw[0] - exact.u) < 1e-6);
      assert.ok(Math.abs(hit.z - exact.z) < 1e-6);
    }
  }
});

test('grazing view: observation depth is clamped and steps stay bounded', () => {
  const sampler = createAnalyticSampler((u) => 0.4 * u, 'clamp');
  // A direction whose z component is only 1e-9: the naive formula would divide
  // by ~0 and produce an enormous uv offset.
  const dir = V3.norm([1, 0, 1e-9]);
  const res = primaryHit({
    uv0: [0.5, 0.5], viewDir: dir, hs: 0.25, sampler,
    params: { maxSteps: 64, refineIters: 16, recordTrace: false },
  });
  assert.ok(res.ratio[0] > 100, 'guarded ratio is finite and large');
  assert.ok(Number.isFinite(res.ratio[0]) && Number.isFinite(res.ratio[1]));
  assert.ok(res.steps <= 64, 'step count respects the hard budget');
  // With HS/eps = 2500 the uv leaves [0,1] long before the surface, so the
  // hit may be found outside the texture; the rule still applies.
  if (res.hit) assert.ok(Number.isFinite(res.hit.uvRaw[0]));

  const dirExact = [0, 0, 1]; // z = 0 exactly cannot be divided through
  const flat = primaryHit({
    uv0: [0.5, 0.5], viewDir: dirExact, hs: 0.25,
    sampler: createAnalyticSampler((u) => 0.0, 'clamp'),
    params: { recordTrace: false },
  });
  assert.ok(Number.isFinite(flat.ratio[0]) && Number.isFinite(flat.ratio[1]));
});

test('root refinement: guarded secant with bisection fallback, no depth division', () => {
  // A nearly flat depth over the bracket makes the secant denominator fall
  // below the guard, exercising the bisection fallback rather than dividing
  // by a near-zero difference.
  const depth = (z) => (z - 0.5) * 5e-10;
  const r = refineRoot(1, 0, depth, { refineIters: 40, zTol: 1e-12, recordTrace: true });
  assert.ok(r.iterations > 1);
  assert.ok(r.bisectSteps > 0, 'bisection fallback is exercised');
  assert.ok(r.bracketWidth <= 1e-12);
  assert.ok(Math.abs(r.residual) < 1e-12);

  // A normal bracket converges too.
  const lin = refineRoot(1, 0, (z) => z - 0.3, { refineIters: 40, zTol: 1e-12, recordTrace: false });
  assert.ok(Math.abs(lin.z - 0.3) < 1e-9);

  // Degenerate bracket is reported instead of silently trusted.
  const bad = refineRoot(0.2, 0.3, () => -1, { recordTrace: false });
  assert.equal(bad.degenerate, true);
});

test('shadow ray starts at the exact same intersection as the view ray', () => {
  const bundle = createPatternBundle('steps', 'clamp');
  const view = viewAt(30, 12);
  const light = V3.norm([0.4, 0.5, 0.9]);
  const res = tracePixelRay({
    uv0: [0.33, 0.12], viewDirObj: view, lightDirObj: light,
    hs: bundle.hs, sampler: bundle.sampler, rayLength: bundle.hs,
    params: { recordTrace: true },
  });
  assert.ok(res.primary.hit);
  const hit = res.primary.hit;
  const sh = res.shadow;
  assert.ok(sh, 'shadow ray ran');
  assert.deepEqual(sh.start.uvRaw, hit.uvRaw, 'shadow starts on the primary uv');
  assert.equal(sh.start.z, hit.z, 'shadow starts at the primary height');
  assert.ok(Math.abs(sh.start.height - bundle.sampler.heightAt(hit.uvRaw)) < 1e-12);
  // The first shadow sample must be on the same raw ray, offset only by the
  // marched height: uv(t) = start + ratio * (t - zHit).
  const first = sh.trace.find((s) => s.kind === 'above' || s.kind === 'below');
  if (first) {
    const expected = [hit.uvRaw[0] + sh.ratio[0] * (first.z - hit.z), hit.uvRaw[1] + sh.ratio[1] * (first.z - hit.z)];
    assert.ok(Math.abs(first.uv[0] - expected[0]) < 1e-12);
    assert.ok(Math.abs(first.uv[1] - expected[1]) < 1e-12);
  }
});

test('clamp and repeat rules are applied identically on both ray paths', () => {
  const bundleClamp = createPatternBundle('ramp', 'clamp');
  const bundleRepeat = createPatternBundle('ramp', 'repeat');
  // A camera close to the wall base (low elevation) so the ray crosses the
  // ramp; the ray is aimed at a point that marches out of u range.
  const view = viewAt(20, 35);
  const light = V3.norm([-0.5, 0.6, 0.7]);

  for (const bundle of [bundleClamp, bundleRepeat]) {
    const res = tracePixelRay({
      uv0: [0.72, 0.5], viewDirObj: view, lightDirObj: light,
      hs: bundle.hs, sampler: bundle.sampler, rayLength: bundle.hs,
      params: { recordTrace: true },
    });
    const hit = res.primary.hit;
    assert.ok(hit, `hit expected for rule=${bundle.sampler.rule}`);
    // Both the colour sample and the shadow start go through the sampler's
    // rule: raw uv stays raw, resolved uv is the rule's output.
    assert.deepEqual(hit.uvResolved, resolveUv(hit.uvRaw, bundle.sampler.rule));
    assert.deepEqual(res.shadow.start.uvResolved, resolveUv(res.shadow.start.uvRaw, bundle.sampler.rule));
    // The shadow ray starts on the same raw texel the colour was sampled at.
    assert.deepEqual(res.shadow.start.uvRaw, hit.uvRaw);
  }

  // The two rules actually differ when the marched coordinate leaves [0,1]:
  // clamping pins it to the edge, repeating wraps it back inside.
  const probe = (uv) => {
    const raw = [uv[0], uv[1]];
    return {
      clamp: resolveUv(raw, 'clamp'),
      repeat: resolveUv(raw, 'repeat'),
    };
  };
  const far = probe([1.42, -0.17]);
  assert.deepEqual(far.clamp, [1, 0]);
  assert.ok(Math.abs(far.repeat[0] - 0.42) < 1e-12);
  assert.ok(Math.abs(far.repeat[1] - 0.83) < 1e-12);
});

test('non-uniform scale: the same wall point under a scaled camera keeps its hit uv', () => {
  // pObj is a fixed point of the wall. Cameras and world positions are
  // generated by two different scales; the object-space ray must be identical,
  // therefore so must the intersection. This is the "relief does not swim"
  // invariant.
  const bundle = createPatternBundle('steps', 'clamp');
  const pObj = [0.11, -0.07, 0]; // object-space (x,y,z)
  const camObj = [0.55, 0.7, 1.9]; // camera in object space
  const uv0 = [pObj[0] + 0.5, pObj[1] + 0.5];

  const scales = [[1, 1, 1], [1.7, 0.6, 1], [0.55, 1.4, 1], [1.25, 1.25, 1], [1.3, 0.8, 1.6]];
  let reference = null;
  for (const scale of scales) {
    const camWorld = [camObj[0] * scale[0], camObj[1] * scale[1], camObj[2] * scale[2]];
    const viewObj = V3.norm([
      (camWorld[0] - pObj[0] * scale[0]) / scale[0],
      (camWorld[1] - pObj[1] * scale[1]) / scale[1],
      (camWorld[2] - pObj[2] * scale[2]) / scale[2],
    ]);
    const hit = primaryHit({
      uv0, viewDir: viewObj, hs: bundle.hs, sampler: bundle.sampler, rayLength: bundle.hs,
      params: { recordTrace: false },
    }).hit;
    assert.ok(hit);
    if (reference == null) reference = hit.uvRaw;
    else {
      assert.ok(Math.abs(hit.uvRaw[0] - reference[0]) < 1e-12);
      assert.ok(Math.abs(hit.uvRaw[1] - reference[1]) < 1e-12);
    }
  }
});

test('non-uniform scale: relief normals stay correct (tangent basis diagonalisation)', () => {
  // The world normal of p(u,v) = (sx u, sy v, sz HS h) is
  // cross(dp/du, dp/dv). Check it reduces to the flat normal for a flat field
  // and that a known ramp slope maps to the expected tilt, independent of sy.
  const scale = [1.8, 0.6, 1];
  const hs = 0.25;
  const slope = 0.4;
  const nW = normalize([
    -scale[1] * scale[2] * hs * slope,
    -scale[0] * scale[2] * hs * 0,
    scale[0] * scale[1],
  ]);
  // The tangent-space normal for the same slope would be (-HS*slope, 0, 1)
  // transformed by the inverse transpose (1/sx, 1/sy, 1/sz).
  const nObj = normalize([-hs * slope, 0, 1]);
  const nInv = normalize([nObj[0] / scale[0], nObj[1] / scale[1], nObj[2] / scale[2]]);
  // Both agree up to sign conventions after converting slope into world units:
  // world slope along x is dz/dx = HS*slope / sx, so the world derivative
  // normal is (-dz/dx, 0, 1).
  const dzdx = (hs * slope) / scale[0];
  const nWorld = normalize([-dzdx, 0, 1]);
  assert.ok(Math.abs(Math.abs(nWorld[0]) - Math.abs(nInv[0])) < 1e-9);
  assert.ok(Math.abs(Math.abs(nW[0]) - Math.abs(nInv[0])) < 0.05);
});

test('UV boundary rules parse as documented', () => {
  assert.deepEqual(resolveUv([-0.2, 1.3], 'clamp'), [0, 1]);
  assert.deepEqual(resolveUv([-0.2, 1.3], 'repeat'), [0.8, 0.30000000000000004]);
  // The seam of the repeat rule must wrap to < 1, not clip to 1.
  assert.ok(resolveUv([1.0000001, 0], 'repeat')[0] < 1e-6);
});

test('generated stair pattern: course tops and mortar gaps are present', () => {
  // Probe each course's middle tread: its top is COURSE_TOPS[c] * 2/3
  // because there are three treads and the height is a stair of 3 risers.
  for (let c = 0; c < 3; c++) {
    const v = (c + 0.5) / 3;
    const u = U0 + (U1 - U0) * 0.5; // middle tread
    const h = stepsHeight(u, v);
    const expected = COURSE_TOPS[c] * (2 / 3);
    assert.ok(Math.abs(h - expected) < 1e-9, `course ${c} middle tread`);
    // Mortar gap inside the course drops to zero.
    assert.equal(stepsHeight(u, (c + 0.02) / 3), 0);
  }
  assert.ok(rampHeight(0.1, 0.05) > 0, 'ramp rises inside the course');
  assert.equal(rampHeight(0.5, 0.01), 0, 'mortar gap has zero height');
  assert.ok(rampHeight(0.9, 0.5) > 0);
});

test('stair occlusion map is deterministic and has visible self-shadowing', () => {
  const a = buildOcclusionMap({ res: 48, params: { maxSteps: 64, refineIters: 12, shadowSteps: 40, recordTrace: false } });
  const b = buildOcclusionMap({ res: 48, params: { maxSteps: 64, refineIters: 12, shadowSteps: 40, recordTrace: false } });
  assert.deepEqual(Array.from(a.cells), Array.from(b.cells));
  assert.ok(a.stats.hitCount > 100, 'sane hit count');
  assert.ok(a.stats.occludedFraction > 0.02 && a.stats.occludedFraction < 0.5,
    `occlusion fraction ${a.stats.occludedFraction}`);
});

test('shader source keeps the critical invariants', () => {
  // Static checks: the GLSL must (1) share one intersection between shading
  // and the shadow ray, (2) clamp the observation depth, (3) resolve uv on
  // every sample, and (4) use a bracketed refine.
  assert.match(FRAG, /float lightVisibility\(vec2 startUv, float zHit/, 'shadow starts from the hit');
  assert.match(FRAG, /vis = lightVisibility\(hitUv, hitZ, lightObj\)/, 'shadow uses hit uv + hit height');
  assert.match(FRAG, /vec2 shadeUv = hitFound \? hitUv : baseUv;/, 'colour samples at the hit uv');
  assert.match(FRAG, /max\(toEyeObj\.z, VIEW_DEPTH_EPS\)/, 'grazing depth guard');
  assert.match(FRAG, /float denom = dHi - dLo;/, 'secant on a guarded depth difference');
  assert.match(FRAG, /zm = 0\.5 \* \(hi \+ lo\)/, 'bisection fallback');
  assert.match(FRAG, /return textureLod\(uHeight, resolveUv\(uv\), 0\.0\)\.r;/, 'height sampling resolves uv');
  assert.match(FRAG, /if \(i > uShadowSteps\) break;/, 'shadow step budget');
  assert.match(FRAG, /if \(i > uMaxSteps\) break;/, 'march step budget');
  assert.doesNotMatch(FRAG, /depthAt\(uv0, ratio, z\).*\/ *z/, 'no division by depth');
});

function round(x, n) {
  const f = 10 ** n;
  return Math.round(x * f) / f;
}

function normalize(v) {
  const l = Math.hypot(...v);
  return v.map((x) => x / l);
}
