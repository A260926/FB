// 展开算法测试：可展开面等边长、翻转显式暴露、锚点姿态只做刚体变换。

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { buildMesh } from '../src/mesh.js';
import { flattenIntrinsic, applyAnchorPose, edgeLengthReport } from '../src/flatten.js';
import { signedTriArea } from '../src/vec.js';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const fixture = JSON.parse(await readFile(path.join(root, 'fixtures', 'workbench.json'), 'utf8'));
const mesh = buildMesh(fixture.mesh.vertices, fixture.mesh.triangles);
const panelById = new Map(fixture.panels.map((p) => [p.id, p]));

function intrinsic(id) {
  const p = panelById.get(id);
  return flattenIntrinsic(mesh, p.triangles, p.anchors);
}

test('可展开裁片 A/B：所有二维边长等于三维边长，比值恒为 1', () => {
  for (const id of ['A', 'B']) {
    const p = panelById.get(id);
    const pose = applyAnchorPose(intrinsic(id), [0, 0], [40, 0]);
    const rows = edgeLengthReport(mesh, p.triangles, pose.positions);
    for (const r of rows) {
      assert.ok(Math.abs(r.ratio - 1) < 1e-9, id + ' 边 ' + r.a + '-' + r.b + ' 发生拉伸');
    }
  }
});

test('可展开裁片不存在翻转，且三角形带符号面积全部为正', () => {
  for (const id of ['A', 'B']) {
    const rep = intrinsic(id).triReport;
    assert.equal(rep.every((r) => !r.flip), true);
    assert.equal(rep.every((r) => r.signedArea2 > 0), true);
    assert.equal(rep.every((r) => r.signedAreaRatio > 0), true);
  }
});

test('翻转扇形：固定锚点后确定性出现负面积三角形，flip 显式为真', () => {
  const rep = intrinsic('S').triReport;
  const flipped = rep.filter((r) => r.flip);
  assert.ok(flipped.length >= 1, '必须至少有一个翻转三角形');
  assert.equal(fixture.reference.panels.S.negativeAreaCount, flipped.length);
  for (const r of flipped) {
    assert.ok(r.signedArea2 < 0, '翻转面积必须保留负号');
    assert.ok(r.signedAreaRatio < 0, '带符号面积比也必须为负，不能取绝对值');
  }
  // 与夹具参考值逐三角形一致。
  rep.forEach((r, i) => {
    assert.ok(Math.abs(r.signedArea2 - fixture.reference.panels.S.signedAreas[i]) < 1e-6);
  });
});

test('带符号面积是手性量：镜像锚点放置使全部面积同时变号', () => {
  const p = panelById.get('A');
  const base = intrinsic('A');
  // 把锚点 B 放到 A 的 -y 方向（旋转 -90°），面积符号不变（纯旋转保手性）。
  const rot = applyAnchorPose(base, [0, 0], [0, -30]);
  const rep = edgeLengthReport(mesh, p.triangles, rot.positions);
  assert.ok(rep.every((r) => Math.abs(r.ratio - 1) < 1e-9));
  // 直接对二维坐标做镜像（反射变手性）：带符号面积必须整体变号。
  const mirrored = new Map();
  for (const [id, q] of rot.positions) mirrored.set(id, [-q[0], q[1]]);
  const tri = mesh.triangles[p.triangles[0]];
  const a1 = signedTriArea(rot.positions.get(tri[0]), rot.positions.get(tri[1]), rot.positions.get(tri[2]));
  const a2 = signedTriArea(mirrored.get(tri[0]), mirrored.get(tri[1]), mirrored.get(tri[2]));
  assert.ok(a1 > 0 && a2 < 0 && Math.abs(a1 + a2) < 1e-9);
});

test('锚点目标位置只施加刚体变换：可展开片边长恒为 1；翻转片各姿态下边长与翻转数不变', () => {
  const poses = [
    [[10, 20], [30, 55]],
    [[-40, -10], [-12, -80]],
    [[0, 0], [5, 0]], // 故意与三维锚点距不同，仍不缩放，只报告误差
  ];
  // 可展开裁片：任何姿态都是等边长。
  for (const id of ['A', 'B']) {
    const p = panelById.get(id);
    const base = intrinsic(id);
    for (const [ta, tb] of poses) {
      const pose = applyAnchorPose(base, ta, tb);
      const rows = edgeLengthReport(mesh, p.triangles, pose.positions);
      assert.ok(rows.every((r) => Math.abs(r.ratio - 1) < 1e-9));
    }
  }
  // 翻转扇形：闭合边内在就有压缩，刚体姿态必须保持每个比值不变。
  const p = panelById.get('S');
  const base = intrinsic('S');
  const refRows = edgeLengthReport(mesh, p.triangles, applyAnchorPose(base, [0, 0], [20, 0]).positions);
  const flipped = base.triReport.filter((r) => r.flip).length;
  for (const [ta, tb] of poses) {
    const pose = applyAnchorPose(base, ta, tb);
    const rows = edgeLengthReport(mesh, p.triangles, pose.positions);
    rows.forEach((r, i) => assert.ok(Math.abs(r.ratio - refRows[i].ratio) < 1e-12));
    const flipped2 = p.triangles
      .map((t) => {
        const tri = mesh.triangles[t];
        return signedTriArea(pose.positions.get(tri[0]), pose.positions.get(tri[1]), pose.positions.get(tri[2])) < -1e-9;
      })
      .filter(Boolean).length;
    assert.equal(flipped, flipped2);
    assert.ok(pose.anchorLengthError >= 0);
  }
  // 第三个姿态的目标锚点距(5)与三维边长不符，必须报告非零误差且拒绝缩放。
  const bad = applyAnchorPose(base, [0, 0], [5, 0]);
  assert.ok(bad.anchorLengthError > 1);
});

test('展开覆盖裁片全部顶点，且所有顶点位置有限', () => {
  for (const id of ['A', 'B', 'S']) {
    const { positions } = intrinsic(id);
    const p = panelById.get(id);
    const vset = new Set();
    p.triangles.forEach((t) => mesh.triangles[t].forEach((v) => vset.add(v)));
    assert.equal(positions.size, vset.size);
    for (const q of positions.values()) assert.ok(Number.isFinite(q[0]) && Number.isFinite(q[1]));
  }
});
