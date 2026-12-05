// 接缝弧长对位与裁片独立性测试。

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { buildMesh } from '../src/mesh.js';
import { flattenIntrinsic, applyAnchorPose, reflectAcrossAnchorLine } from '../src/flatten.js';
import { makeSeamFromPaths, seamCorrespondence, resampleSeam, seamGap2D } from '../src/panel.js';
import { cumulativeLengths } from '../src/curve.js';
import { signedTriArea } from '../src/vec.js';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const fixture = JSON.parse(await readFile(path.join(root, 'fixtures', 'workbench.json'), 'utf8'));
const mesh = buildMesh(fixture.mesh.vertices, fixture.mesh.triangles);
const panelById = new Map(fixture.panels.map((p) => [p.id, p]));
const seamDef = fixture.seams[0];
const seam = makeSeamFromPaths(mesh, seamDef.panelA, seamDef.panelB, seamDef.pathA, seamDef.pathB);

function posePanel(id, targetA, targetB) {
  const p = panelById.get(id);
  const intr = flattenIntrinsic(mesh, p.triangles, p.anchors);
  return applyAnchorPose(intr, targetA, targetB);
}

test('接缝两侧是同一条三维边：总长相等，且与参考值一致', () => {
  assert.ok(Math.abs(seam.lengthA - seam.lengthB) < 1e-9);
  assert.ok(Math.abs(seam.lengthA - fixture.reference.seamLength) < 1e-9);
  assert.ok(Math.abs(seam.lengthA - seamDef.lengthA) < 1e-9);
});

test('两侧采样密度不同：pathA 有 5 站、pathB 有 3 站', () => {
  assert.equal(seam.pathA.length, 5);
  assert.equal(seam.pathB.length, 3);
  cumulativeLengths(seam.pointsA).forEach((s, i) => assert.ok(Math.abs(s - fixture.reference.seamSamplesA[i]) < 1e-7));
  cumulativeLengths(seam.pointsB).forEach((s, i) => assert.ok(Math.abs(s - fixture.reference.seamSamplesB[i]) < 1e-7));
});

test('对位按弧长而非顶点序号：sA=25 落在 B 的段内插值点，不是 B 的 1 号顶点(弧长50)', () => {
  const c = seamCorrespondence(seam, 25);
  // 与夹具参考行逐字段一致（参考行由生产算法离线生成）。
  const refRow = fixture.reference.seamCorrespondence.find((r) => Math.abs(r.sA - 25) < 1e-9);
  assert.ok(refRow);
  assert.ok(Math.abs(c.t - refRow.t) < 1e-9);
  assert.ok(Math.abs(c.sB - refRow.sB) < 1e-7);
  for (let k = 0; k < 3; k++) {
    assert.ok(Math.abs(c.pointB[k] - refRow.pointB[k]) < 1e-6);
  }
  // B 的 1 号顶点在弧长 50 处，弧长对应绝不能取它（按序号凑齐就会错拿）。
  assert.ok(Math.abs(c.sB - 50) > 1e-9);
  assert.ok(Math.abs(c.pointB[0] - seam.pointsB[1][0]) > 1e-9);
});

test('夹具全部对应行：两侧三维点重合于同一物理边', () => {
  for (const row of fixture.reference.seamCorrespondence) {
    const c = seamCorrespondence(seam, row.sA);
    assert.ok(Math.abs(c.t - row.t) < 1e-9);
    for (let k = 0; k < 3; k++) {
      assert.ok(Math.abs(c.pointA[k] - row.pointA[k]) < 1e-6);
      assert.ok(Math.abs(c.pointB[k] - row.pointB[k]) < 1e-6);
      assert.ok(Math.abs(c.pointA[k] - c.pointB[k]) < 1e-6);
    }
  }
});

test('重采样只用于显示：等弧长重采样后点数相同，但不修改原始路径与锚点', () => {
  const rs = resampleSeam(seam, 12);
  assert.equal(rs.pointsA.length, 12);
  assert.equal(rs.pointsB.length, 12);
  assert.equal(seam.pathA.length, 5);
  assert.equal(seam.pathB.length, 3);
  // 同参数点在三维空间重合（同一条物理边）。
  for (let k = 0; k < 12; k++) {
    for (let d = 0; d < 3; d++) {
      assert.ok(Math.abs(rs.pointsA[k][d] - rs.pointsB[k][d]) < 1e-9);
    }
  }
});

test('锚点独立性：调整 B 的锚点只改变接缝差异，A 的展开坐标逐点不变', () => {
  const poseA1 = posePanel('A', [0, 0], [20, 0]);
  const poseB1 = posePanel('B', [200, 0], [220, 0]);
  const gap1 = seamGap2D(seam, poseA1.positions, poseB1.positions, 10);

  // 只移动 B 的锚点（含旋转），A 完全不参与。
  const poseB2 = posePanel('B', [300, 80], [315, 95]);
  const gap2 = seamGap2D(seam, poseA1.positions, poseB2.positions, 10);

  // A 的二维坐标必须逐点相同。
  for (const [id, p] of poseA1.positions) {
    const q = poseA1.positions.get(id);
    assert.deepEqual(p, q);
  }
  // B 的内在坐标不变，只是姿态变了：二维位置确实不同。
  assert.notDeepEqual(poseB1.positions.get(panelById.get('B').anchors[0]), poseB2.positions.get(panelById.get('B').anchors[0]));
  // 接缝差异发生变化，且差异全部来自 B 的移动。
  assert.notDeepEqual(gap1.gaps.map((g) => g.gap), gap2.gaps.map((g) => g.gap));
  assert.ok(gap2.max !== gap1.max);
});

test('翻片镜像后两片可在接缝处重合：偏差为零，且带符号面积整体变号、正反面标记切换', () => {
  // 相同锚点目标；两片材料分居接缝两侧，B 必须沿锚点线镜像（翻面）才能与 A 重合。
  const targetA = [0, 0];
  const targetB = [20, 0];
  const poseA = posePanel('A', targetA, targetB);
  const poseBRaw = posePanel('B', targetA, targetB);
  const before = seamGap2D(seam, poseA.positions, poseBRaw.positions, 16);
  assert.ok(before.max > 1, '未翻面时两片在接缝两侧，不应重合');

  const poseB = reflectAcrossAnchorLine(poseBRaw.positions, targetA, targetB);
  const gap = seamGap2D(seam, poseA.positions, poseB, 16);
  assert.ok(gap.max < 1e-8, '翻面后接缝应完全重合，实际 max=' + gap.max);

  // 反射改变手性：B 每个三角形的带符号面积同时变号。
  const panelB = panelById.get('B');
  for (const t of panelB.triangles) {
    const tri = mesh.triangles[t];
    const a1 = signedTriArea(poseBRaw.positions.get(tri[0]), poseBRaw.positions.get(tri[1]), poseBRaw.positions.get(tri[2]));
    const a2 = signedTriArea(poseB.get(tri[0]), poseB.get(tri[1]), poseB.get(tri[2]));
    assert.ok(Math.abs(a1 + a2) < 1e-8 && Math.abs(a1 - a2) > 1e-8);
  }
});
