// 工作区保存/重开测试：锚点身份（顶点 id）与接边关系在序列化后保持。

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { buildMesh } from '../src/mesh.js';
import { flattenIntrinsic, applyAnchorPose } from '../src/flatten.js';
import { makeSeamFromPaths, seamGap2D } from '../src/panel.js';
import { createWorkspace, initializeAnchorTargets, serializeWorkspace, loadWorkspace, displayedSide } from '../src/state.js';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const fixture = JSON.parse(await readFile(path.join(root, 'fixtures', 'workbench.json'), 'utf8'));
const mesh = buildMesh(fixture.mesh.vertices, fixture.mesh.triangles);

function buildIntrinsicMap() {
  const m = new Map();
  for (const p of fixture.panels) {
    m.set(p.id, flattenIntrinsic(mesh, p.triangles, p.anchors));
  }
  return m;
}

function gapForState(state) {
  const seamDef = fixture.seams[0];
  const seam = makeSeamFromPaths(mesh, seamDef.panelA, seamDef.panelB, seamDef.pathA, seamDef.pathB);
  const byId = new Map(state.panels.map((p) => [p.id, p]));
  const psA = byId.get('A');
  const psB = byId.get('B');
  const intrA = flattenIntrinsic(mesh, fixture.panels.find((p) => p.id === 'A').triangles, psA.anchorVertices);
  const intrB = flattenIntrinsic(mesh, fixture.panels.find((p) => p.id === 'B').triangles, psB.anchorVertices);
  const poseA = applyAnchorPose(intrA, psA.anchorTargets[0], psA.anchorTargets[1]);
  const poseB = applyAnchorPose(intrB, psB.anchorTargets[0], psB.anchorTargets[1]);
  return seamGap2D(seam, poseA.positions, poseB.positions, 12);
}

test('初始工作区锚点身份等于夹具顶点 id，且各片独立', () => {
  const state = initializeAnchorTargets(createWorkspace(fixture), buildIntrinsicMap());
  const fpA = fixture.panels.find((p) => p.id === 'A');
  const fpB = fixture.panels.find((p) => p.id === 'B');
  assert.deepEqual(state.panels[0].anchorVertices, fpA.anchors);
  assert.deepEqual(state.panels[1].anchorVertices, fpB.anchors);
  assert.notDeepEqual(state.panels[0].anchorTargets, state.panels[1].anchorTargets);
  assert.equal(displayedSide(state.panels[0]), 'front');
});

test('保存再重开：锚点身份、目标位置、翻面标记逐字段恢复，重算接缝差异一致', () => {
  const state = initializeAnchorTargets(createWorkspace(fixture), buildIntrinsicMap());
  // 调整 B 的锚点（另一片 A 不动），并把 B 翻面。
  const psB = state.panels.find((p) => p.id === 'B');
  psB.anchorTargets = [
    [137, 42],
    [151, 61],
  ];
  psB.turnedOver = true;
  const gapBefore = gapForState(state);

  const text = serializeWorkspace(state);
  const reopened = loadWorkspace(fixture, text);
  assert.deepEqual(reopened.panels.find((p) => p.id === 'B').anchorVertices, psB.anchorVertices);
  assert.deepEqual(reopened.panels.find((p) => p.id === 'B').anchorTargets, [[137, 42], [151, 61]]);
  assert.equal(reopened.panels.find((p) => p.id === 'B').turnedOver, true);
  assert.equal(displayedSide(reopened.panels.find((p) => p.id === 'B')), 'back');

  const gapAfter = gapForState(reopened);
  assert.equal(gapAfter.max, gapBefore.max);
  assert.deepEqual(gapAfter.gaps.map((g) => g.gap), gapBefore.gaps.map((g) => g.gap));
});

test('边界重采样不更换锚点身份：重开后锚点仍是原顶点 id', () => {
  const state = initializeAnchorTargets(createWorkspace(fixture), buildIntrinsicMap());
  const reopened = loadWorkspace(fixture, serializeWorkspace(state));
  for (const p of reopened.panels) {
    const fp = fixture.panels.find((q) => q.id === p.id);
    assert.deepEqual(p.anchorVertices, fp.anchors);
  }
});

test('损坏或不兼容的保存数据显式报错，不静默替换锚点', () => {
  assert.throws(() => loadWorkspace(fixture, JSON.stringify({ version: 99, panels: [] })), /版本/);
  assert.throws(
    () =>
      loadWorkspace(fixture, JSON.stringify({
        version: 1,
        panels: [{ id: 'A', anchorVertices: [0, 999], anchorTargets: [[0, 0], [1, 0]] }],
      })),
    /锚点顶点不存在/,
  );
  assert.throws(
    () =>
      loadWorkspace(fixture, JSON.stringify({
        version: 1,
        panels: [{ id: 'A', anchorVertices: [10, 13], anchorTargets: [[0, 0], [1, 0]] }],
      })),
    /不属于该裁片/,
  );
});
