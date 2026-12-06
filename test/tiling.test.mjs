// 领域算法测试：边界正交、交角保持、Möbius 等距、面身份稳定、去重与无夹取。
// 运行：node --test
import { test } from 'node:test';
import assert from 'node:assert/strict';

import {
  cabs2, cabs, csub, cmul, cconj, cexp, cross,
} from '../src/complex.mjs';
import {
  identity, translation, rotation, apply, compose, inverse, checkSU11,
  scaleAt, viewTransform, hyperbolicDistance,
} from '../src/mobius.mjs';
import {
  geodesicCircle, orthogonalityResidual, reflectIn, arcPoints,
  applyIsometry, composeIsometry, interiorAngle, reflectionMatrix,
} from '../src/geometry.mjs';
import {
  classify, basePolygon, baseReflections, generateTiling, canonicalKey,
  faceVertices, faceCenter, pointInFace, pickFace,
} from '../src/tiling.mjs';
import { buildFrame, screenToDisk } from '../src/render.mjs';

const TOL = 1e-9;

test('几何分类：双曲 / 欧氏 / 球面 / 无效', () => {
  assert.equal(classify(5, 4).kind, 'hyperbolic');
  assert.equal(classify(7, 3).kind, 'hyperbolic');
  assert.equal(classify(3, 7).kind, 'hyperbolic');
  assert.equal(classify(4, 4).kind, 'euclidean');
  assert.equal(classify(3, 6).kind, 'euclidean');
  assert.equal(classify(6, 3).kind, 'euclidean');
  assert.equal(classify(3, 3).kind, 'spherical');
  assert.equal(classify(5, 3).kind, 'spherical');
  // 1/4+1/5 = 0.45 < 0.5，{4,5} 本身就是双曲镶嵌
  assert.equal(classify(4, 5).kind, 'hyperbolic');
  assert.equal(classify(3, 4).kind, 'spherical'); // 正八面体
  assert.equal(classify(5, 4).kind, 'hyperbolic');
  assert.equal(classify(2, 5).kind, 'invalid');
  assert.equal(classify(3.5, 4).kind, 'invalid');
});

test('基底面边测地线与单位圆正交（{5,4} 与 {7,3}）', () => {
  for (const [p, q] of [[5, 4], [7, 3]]) {
    const verts = basePolygon(p, q);
    const edges = baseReflections(verts);
    assert.equal(edges.length, p);
    for (const e of edges) {
      assert.ok(orthogonalityResidual(e.geo) < 1e-12);
      // 边的端点必须落在该测地线上
      for (const z of [e.u, e.v]) {
        if (e.geo.center === null) {
          assert.ok(Math.abs(cross(e.geo.direction, z)) < 1e-10);
        } else {
          const d = cabs(csub(z, e.geo.center));
          assert.ok(Math.abs(d - e.geo.radius) < 1e-10);
        }
      }
      assert.ok(cabs2(e.u) < 1 && cabs2(e.v) < 1);
    }
  }
});

test('直径退化：过原点的测地线是直线段，不是普通圆', () => {
  const geo = geodesicCircle([0.3, 0], [-0.8, 0]);
  assert.equal(geo.center, null);
  const pts = arcPoints([0.3, 0], [-0.8, 0], 8);
  for (const [x, y] of pts) assert.ok(Math.abs(y) < 1e-15);
});

test('基底面每个顶点的内角为 2π/q', () => {
  for (const [p, q] of [[5, 4], [7, 3], [3, 7], [8, 3]]) {
    const verts = basePolygon(p, q);
    const edges = baseReflections(verts);
    for (let k = 0; k < p; k++) {
      const w = verts[k];
      const incoming = edges[(k - 1 + p) % p]; // v 端为 w
      const outgoing = edges[k]; // u 端为 w
      const ang = interiorAngle(w, incoming, outgoing);
      assert.ok(Math.abs(ang - (2 * Math.PI) / q) < 1e-9,
        `{${p},${q}} vertex ${k}: angle ${ang} vs ${2 * Math.PI / q}`);
    }
  }
});

test('反射保持圆盘且为对合', () => {
  const verts = basePolygon(5, 4);
  const edges = baseReflections(verts);
  const samples = [[0, 0], [0.2, 0.1], [-0.5, 0.3], [0.9, -0.1], verts[0]];
  for (const e of edges) {
    for (const z of samples) {
      const rz = reflectIn(e.geo, z);
      assert.ok(cabs2(rz) < 1, '反射像必须仍在开圆盘内');
      const back = reflectIn(e.geo, rz);
      assert.ok(cabs2(csub(back, z)) < 1e-10, '反射对合');
    }
    // 边上的点反射后不动
    const mid = arcPoints(e.u, e.v, 4)[2];
    const rm = reflectIn(e.geo, mid);
    assert.ok(cabs2(csub(rm, mid)) < 1e-9);
  }
});

test('SU(1,1) Möbius 变换基本性质', () => {
  const t = [0.35, -0.2];
  const g = translation(t);
  assert.ok(checkSU11(g));
  const moved = apply(g, [0, 0]);
  assert.ok(cabs2(csub(moved, t)) < 1e-14);
  const gi = inverse(g);
  assert.ok(checkSU11(gi));
  for (const z of [[0, 0], [0.5, 0.5], [-0.9, 0.2]]) {
    const back = apply(gi, apply(g, z));
    assert.ok(cabs2(csub(back, z)) < 1e-11);
    assert.ok(cabs2(apply(g, z)) < 1);
  }
  const h = compose(g, rotation(0.7));
  assert.ok(checkSU11(h));
  // 旋转保持到原点距离
  const r = rotation(1.1);
  assert.ok(Math.abs(cabs(apply(r, [0.4, -0.2])) - Math.hypot(0.4, -0.2)) < 1e-12);
  // 双曲距离不变
  const a = [0.2, 0.1];
  const b = [-0.3, 0.4];
  assert.ok(Math.abs(
    hyperbolicDistance(apply(g, a), apply(g, b)) - hyperbolicDistance(a, b),
  ) < 1e-10);
});

test('Möbius 变换保持与边界的正交性和测地线交角', () => {
  const verts = basePolygon(7, 3);
  const edges = baseReflections(verts);
  const g = compose(translation([0.6, -0.35]), rotation(0.9));
  for (const e of edges) {
    const u2 = apply(g, e.u);
    const v2 = apply(g, e.v);
    const geo2 = geodesicCircle(u2, v2);
    assert.ok(orthogonalityResidual(geo2) < 1e-9, '变换后的边仍与边界正交');
  }
  // 顶点内角不变（保角性）
  const mapEdge = (e) => {
    const u2 = apply(g, e.u);
    const v2 = apply(g, e.v);
    return { u: u2, v: v2, geo: geodesicCircle(u2, v2) };
  };
  for (let k = 0; k < verts.length; k++) {
    const w = apply(g, verts[k]);
    const incoming = mapEdge(edges[(k - 1 + verts.length) % verts.length]);
    const outgoing = mapEdge(edges[k]);
    const ang = interiorAngle(w, incoming, outgoing);
    assert.ok(Math.abs(ang - (2 * Math.PI) / 3) < 1e-8);
  }
});

test('反射群 BFS：键唯一、面顶点在盘内、存在重复消除', () => {
  const tiling = generateTiling(5, 4, { maxDepth: 6, maxFaces: 2000 });
  assert.equal(tiling.faces.size, tiling.order.length);
  assert.ok(tiling.faces.size > 500);
  const dup = tiling.dedupLog.filter((e) => e.duplicateOf !== null);
  assert.ok(dup.length > 0, '不同反射路径必须产生重复并被消除');
  // 每个被消除的键确实已存在
  for (const e of dup) assert.ok(tiling.faces.has(e.key));
  for (const key of tiling.order) {
    const face = tiling.faces.get(key);
    const vs = faceVertices(face, tiling.base);
    for (const z of vs) {
      assert.ok(cabs2(z) < 1, '模型空间顶点严格位于开圆盘内，无夹取');
    }
    assert.ok(cabs2(faceCenter(face)) < 1);
  }
});

test('规范键：同一群元素的不同词给出相同身份', () => {
  const verts = basePolygon(5, 4);
  const edges = baseReflections(verts);
  const identityIso = { anti: false, m: [[[1, 0], [0, 0]], [[0, 0], [1, 0]]] };
  // 沿同一条边反射两次 = 恒等（词 r0·r0 与空词是同一群元素）
  const twice = composeIsometry(edges[0].reflection, edges[0].reflection);
  assert.equal(twice.anti, false);
  assert.equal(canonicalKey(twice), canonicalKey(identityIso));
});

test('面身份在视点移动后保持，点选不跳面（{5,4} 与 {7,3}）', () => {
  for (const [p, q] of [[5, 4], [7, 3]]) {
    const tiling = generateTiling(p, q, { maxDepth: 7, maxFaces: 2500 });
    const viewpoints = [[0, 0], [0.5, 0], [-0.4, 0.6], [0.85, -0.3], [-0.7, -0.7]];
    const probeKeys = tiling.order.slice(0, 40);
    for (const vp of viewpoints) {
      const g = viewTransform(vp, 0);
      const vertsOf = new Map();
      const centers = new Map();
      for (const key of probeKeys) {
        const face = tiling.faces.get(key);
        vertsOf.set(key, faceVertices(face, tiling.base).map((v) => apply(g, v)));
        centers.set(key, apply(g, faceCenter(face)));
      }
      for (const key of probeKeys) {
        const z = centers.get(key);
        assert.ok(cabs2(z) < 1);
        const hit = pickFace(z, tiling.faces, probeKeys, (k) => vertsOf.get(k), centers);
        assert.equal(hit, key, `{${p},${q}} 视点 ${vp} 下面的中心点选身份必须不变`);
      }
    }
  }
});

test('去重日志：多个不同反射词映射到同一面身份，且与面表一致', () => {
  const tiling = generateTiling(5, 4, { maxDepth: 6, maxFaces: 2000 });
  const wordsByKey = new Map();
  for (const e of tiling.dedupLog) {
    if (!wordsByKey.has(e.key)) wordsByKey.set(e.key, []);
    wordsByKey.get(e.key).push(e.word);
  }
  // 基底面：空词、以及每条边的二次反射都指向同一身份
  const rootKey = tiling.order[0];
  const rootWords = wordsByKey.get(rootKey);
  assert.ok(rootWords.some((w) => w.length === 0));
  assert.ok(rootWords.some((w) => w.length === 2 && w[0] === w[1]));
  // 每个键都对应面表中的一个真实面
  for (const key of wordsByKey.keys()) assert.ok(tiling.faces.has(key));
  // 所有非首次出现都被标记为重复
  const seen = new Set();
  let dupCheck = 0;
  for (const e of tiling.dedupLog) {
    if (seen.has(e.key)) {
      assert.equal(e.duplicateOf, e.key);
      dupCheck += 1;
    } else {
      assert.equal(e.duplicateOf, null);
      seen.add(e.key);
    }
  }
  assert.ok(dupCheck > 0);
});

test('反射矩阵与直接圆反演公式一致', () => {
  const verts = basePolygon(5, 4);
  const edges = baseReflections(verts);
  let maxErr = 0;
  for (const e of edges) {
    const iso = reflectionMatrix(e.geo);
    for (const z of [[0, 0], [0.2, 0.4], [-0.7, 0.1], [0.5, -0.6]]) {
      maxErr = Math.max(maxErr, cabs2(csub(reflectIn(e.geo, z), applyIsometry(iso, z))));
    }
  }
  assert.ok(maxErr < 1e-24);
});

test('每个基底顶点恰好有 q 个面在该处相接（{5,4} 与 {7,3}）', () => {
  for (const [p, q] of [[5, 4], [7, 3]]) {
    const t = generateTiling(p, q, { maxDepth: 8, maxFaces: 3000 });
    for (let k = 0; k < p; k++) {
      const v = t.base[k];
      let count = 0;
      for (const key of t.order) {
        const fv = faceVertices(t.faces.get(key), t.base);
        if (fv.some((z) => cabs2(csub(z, v)) < 1e-14)) count += 1;
      }
      assert.equal(count, q, `{${p},${q}} 顶点 ${k} 应有 ${q} 个面相接，实际 ${count}`);
    }
  }
});

test('点选：基底中心命中基底面，盘外返回 null 而非夹取', () => {
  const tiling = generateTiling(7, 3, { maxDepth: 5, maxFaces: 1500 });
  const vertsOf = (key) => faceVertices(tiling.faces.get(key), tiling.base);
  const centers = new Map(tiling.order.map((k) => [k, faceCenter(tiling.faces.get(k))]));
  assert.equal(pickFace([0, 0], tiling.faces, tiling.order, vertsOf, centers), tiling.order[0]);
  assert.equal(screenToDisk(0, 0, 100, 100, 90), null); // 圆盘外
});

test('buildFrame：靠近边界时按投影尺寸剪枝且所有点仍在开圆盘内', () => {
  const tiling = generateTiling(5, 4, { maxDepth: 12, maxFaces: 4000 });
  for (const vp of [[0, 0], [0.9, 0.4], [-0.95, -0.2]]) {
    const frame = buildFrame(tiling, { viewpoint: vp, heading: 0 },
      { radiusPx: 320, minScreenPx: 4, maxFaces: 2500 });
    assert.ok(frame.faces.length > 40);
    assert.ok(frame.stats.prunedFrontier > 0, '应出现投影尺寸前沿');
    for (const f of frame.faces) {
      for (const z of f.verts) {
        assert.ok(cabs2(z) < 1, '禁止把超界点夹回圆内——Möbius 像本就在盘内');
      }
      assert.ok(cabs2(f.center) < 1);
    }
  }
  // 阈值为 0 时不做尺寸裁剪，全部已生成面都保留
  const full = buildFrame(tiling, { viewpoint: [0.9, 0.4], heading: 0 },
    { radiusPx: 320, minScreenPx: 0, maxFaces: 5000 });
  assert.equal(full.stats.sizeCulled, 0);
  assert.equal(full.faces.length, tiling.faces.size);
});

test('细化范围随视点靠近边界而变化，且根面恒可见', () => {
  const tiling = generateTiling(7, 3, { maxDepth: 14, maxFaces: 4000 });
  const near = buildFrame(tiling, { viewpoint: [0.92, 0], heading: 0 }, { minScreenPx: 8 });
  const mid = buildFrame(tiling, { viewpoint: [0.4, 0], heading: 0 }, { minScreenPx: 8 });
  assert.notDeepEqual(near.stats.depthRange, mid.stats.depthRange);
  assert.ok(near.faces.some((f) => f.key === tiling.order[0]));
});

test('缩放因子与 frame 顶点一致（共形性）', () => {
  const g = translation([0.5, 0.5]);
  const z = [0.2, -0.3];
  const eps = 1e-6;
  const dz = [eps, 0];
  const finite = cabs(csub(apply(g, [z[0] + eps, z[1]]), apply(g, z))) / eps;
  assert.ok(Math.abs(finite - scaleAt(g, z)) < 1e-5);
});

test('页面拖拽公式 g′=T_b∘T_a^{-1}∘g 是圆盘等距且抓取点精确随动', () => {
  let g = viewTransform([0.3, -0.2], 0.4);
  const grabA = [0.15, 0.25]; // 抓取点（圆盘坐标）
  const grabB = [-0.35, 0.4]; // 拖动目标
  const move = compose(translation(grabB), inverse(translation(grabA)));
  const g2 = compose(move, g);
  assert.ok(checkSU11(g2));
  // a、b 是屏幕（视图）坐标：旧视图下位于屏幕点 a 的模型点 z = g^{-1}(a)，
  // 拖拽后必须精确出现在屏幕点 b，而不是做像素平移。
  const modelPoint = apply(inverse(g), grabA);
  const after = apply(g2, modelPoint);
  assert.ok(cabs2(csub(after, grabB)) < 1e-12);
  assert.ok(cabs2(grabA) < 1 && cabs2(grabB) < 1 && cabs2(after) < 1);
  // 多轮真实屏幕拖拽：a、b 始终是屏幕圆盘坐标（与 app 事件流一致）。
  // 每轮做 a→b 再 b→a 的往返，视图等距必须数值闭合，且视点始终严格在开圆盘内。
  let drift = identity();
  for (let i = 0; i < 10; i++) {
    const a = [0.3 * Math.cos(i), 0.3 * Math.sin(i * 1.3)];
    const b = [a[0] + 0.15 * Math.sin(i * 2.1), a[1] + 0.15 * Math.cos(i)];
    const m = compose(translation(b), inverse(translation(a)));
    const gThere = compose(m, g);
    const gBack = compose(inverse(m), gThere);
    assert.ok(checkSU11(gThere) && checkSU11(gBack));
    assert.ok(cabs2(apply(inverse(gThere), [0, 0])) < 1);
    // 往返后与原视图的差异应仅为浮点误差
    const z = [0.21, -0.37];
    assert.ok(cabs2(csub(apply(gBack, z), apply(g, z))) < 1e-12);
    g = gThere;
    drift = compose(m, drift);
  }
  // 再叠加若干小步随机屏幕拖拽，视点仍不出圆盘
  let seed = 7;
  const rnd = () => { seed = (seed * 16807) % 2147483647; return seed / 2147483647; };
  for (let i = 0; i < 8; i++) {
    const a = [(rnd() - 0.5) * 0.8, (rnd() - 0.5) * 0.8];
    const b = [a[0] + (rnd() - 0.5) * 0.2, a[1] + (rnd() - 0.5) * 0.2];
    g = compose(compose(translation(b), inverse(translation(a))), g);
    assert.ok(checkSU11(g));
    assert.ok(cabs2(apply(inverse(g), [0, 0])) < 1, '视点永不越出圆盘，无需夹取');
  }
});

test('滚轮旋转与拖拽复合后，面身份键不变、点选仍稳定', () => {
  const tiling = generateTiling(7, 3, { maxDepth: 7, maxFaces: 2500 });
  let g = compose(rotation(0.6), viewTransform([0.6, 0.25], 0));
  g = compose(compose(translation([-0.2, 0.3]), inverse(translation([0.1, -0.1]))), g);
  const keys = tiling.order.slice(0, 30);
  const centers = new Map(keys.map((k) => [k, apply(g, faceCenter(tiling.faces.get(k)))]));
  for (const key of keys) {
    const z = centers.get(key);
    let hit = null;
    for (const k2 of keys) {
      const f = tiling.faces.get(k2);
      const verts = faceVertices(f, tiling.base).map((v) => apply(g, v));
      if (pointInFace(z, verts, centers.get(k2))) { hit = k2; break; }
    }
    assert.equal(hit, key);
  }
});
