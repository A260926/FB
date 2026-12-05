// Numeric tests for the browser-side math module. Runs with node --test,
// no browser or dependencies required. Mirrors the Go test cases so the
// JS preview and the Go backend cannot silently diverge.
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';

import * as m from '../web/js/math.js';

const here = path.dirname(fileURLToPath(import.meta.url));
const fx = JSON.parse(await readFile(path.join(here, '..', 'fixtures', 'sample.json'), 'utf8'));
const v = (a) => m.vec3(a[0], a[1], a[2]);
const frameAt = (p) => ({ p, q: { w: 1, x: 0, y: 0, z: 0 } });

test('fixture: keep_world reinterprets local coordinates, world pose fixed', () => {
  const oldBase = frameAt(v(fx.frameTranslation));
  const newBase = frameAt(v(fx.newFrameTranslation));
  const local = frameAt(v(fx.localPoint));

  const worldBefore = m.tipWorldPose(oldBase, local);
  const newLocal = { ...local, p: m.recalibrateKeepWorld(oldBase, newBase, local).p };
  const worldAfter = m.tipWorldPose(newBase, newLocal);

  assert.deepEqual(round(newLocal.p), round(v(fx.keepWorldExpectedLocal)));
  assert.deepEqual(round(worldAfter.p), round(worldBefore.p));
});

test('fixture: move_with_frame keeps local, world path rides with frame', () => {
  const oldBase = frameAt(v(fx.frameTranslation));
  const newBase = frameAt(v(fx.newFrameTranslation));
  const local = frameAt(v(fx.localPoint));

  const kept = m.recalibrateMoveWithFrame(local);
  assert.deepEqual(round(kept.p), round(local.p));
  const worldAfter = m.tipWorldPose(newBase, kept);
  assert.deepEqual(round(worldAfter.p), round(v(fx.moveWithFrameExpectedWorld)));
});

test('the two recalibration saves are not the same operation', () => {
  const oldBase = frameAt(v(fx.frameTranslation));
  const newBase = frameAt(v(fx.newFrameTranslation));
  const local = frameAt(v(fx.localPoint));
  const keep = m.recalibrateKeepWorld(oldBase, newBase, local);
  const move = m.recalibrateMoveWithFrame(local);
  assert.notDeepEqual(round(keep.p), round(move.p));
});

test('coordinate round trip through a tilted frame', () => {
  const base = { p: m.vec3(300, 0, 50), q: m.fromAxisAngle(m.vec3(0, 1, 0), 0.4363) };
  const local = { p: m.vec3(80, 60, 120), q: m.fromAxisAngle(m.vec3(0, 0, 1), 0.2) };
  const world = m.tipWorldPose(base, local);
  const back = m.compose(base, m.poseInFrame(world, base));
  assert.ok(dist(back.p, world.p) < 1e-9);
  assert.ok(Math.abs(quatDot(back.q, world.q)) > 1 - 1e-12);
});

test('slerp takes the shortest arc near a half turn, sign invariant', () => {
  const q0 = { w: 1, x: 0, y: 0, z: 0 };
  const q1 = m.fromAxisAngle(m.vec3(0, 0, 1), (178 * Math.PI) / 180);
  const q1Opp = { w: -q1.w, x: -q1.x, y: -q1.y, z: -q1.z };

  let prev = 0;
  for (let k = 0; k <= 20; k++) {
    const t = k / 20;
    const a = m.axisAngle(m.slerp(q0, q1, t)).angle;
    const b = m.axisAngle(m.slerp(q0, q1Opp, t)).angle;
    assert.ok(Math.abs(a - b) < 1e-10);
    assert.ok(a >= prev - 1e-12);
    assert.ok(a <= Math.PI + 1e-12);
    prev = a;
  }
  const mid = m.axisAngle(m.slerp(q0, q1, 0.5)).angle;
  assert.ok(Math.abs(mid - (89 * Math.PI) / 180) < 1e-10);
});

test('flange = tip composed with inverse tool offset, including orientation', () => {
  const tip = { p: m.vec3(10, 20, 300), q: m.fromAxisAngle(m.vec3(0, 0, 1), 0.5) };
  const toolTip = { p: m.vec3(0, 35, 120), q: m.fromAxisAngle(m.vec3(1, 0, 0), 0.17) };
  const flange = m.flangeWorldPose(tip, toolTip);
  const rebuilt = m.compose(flange, toolTip);
  assert.ok(dist(rebuilt.p, tip.p) < 1e-9);
  assert.ok(Math.abs(quatDot(rebuilt.q, tip.q)) > 1 - 1e-12);
  assert.notDeepEqual(round(flange.p), round(tip.p));
});

test('unit switch never rescales stored millimetres', () => {
  const stored = 25.4;
  assert.equal(m.toMm(1, 'in'), 25.4);
  assert.equal(m.fromMm(stored, 'in'), 1);
  // Toggling the display unit leaves the stored value exactly untouched.
  assert.equal(m.toMm(m.fromMm(stored, 'in'), 'in'), stored);
  assert.equal(m.toMm(m.fromMm(stored, 'mm'), 'mm'), stored);
});

test('quaternion opposite signs rotate vectors identically', () => {
  const q = m.fromAxisAngle(m.vec3(0, 1, 0), 1.1);
  const v0 = m.vec3(1, 2, 3);
  const a = m.qrotate(q, v0);
  const b = m.qrotate({ w: -q.w, x: -q.x, y: -q.y, z: -q.z }, v0);
  assert.ok(dist(a, b) < 1e-12);
});

test('axisAngle canonicalizes quaternion sign to the shortest rotation', () => {
  const q = m.fromAxisAngle(m.vec3(0, 0, 1), 2.5);
  const opp = { w: -q.w, x: -q.x, y: -q.y, z: -q.z };
  const a = m.axisAngle(q);
  const b = m.axisAngle(opp);
  assert.ok(Math.abs(a.angle - 2.5) < 1e-12);
  assert.ok(Math.abs(b.angle - 2.5) < 1e-12);
  assert.ok(a.angle <= Math.PI && b.angle <= Math.PI);
  assert.ok(dist(a.axis, b.axis) < 1e-12);
});

function round(p) {
  return { x: Number(p.x.toFixed(9)), y: Number(p.y.toFixed(9)), z: Number(p.z.toFixed(9)) };
}
function dist(a, b) {
  return m.vnorm(m.vsub(a, b));
}
function quatDot(a, b) {
  return a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
}
